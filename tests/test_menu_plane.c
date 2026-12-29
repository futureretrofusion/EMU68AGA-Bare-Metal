/* The menu over Picasso96's screen, against a made-up VC4 HVS: display-list RAM,
 * a list register that latches once a frame, a card that moves its pointer and
 * switches lists whenever it likes.
 * gcc -O1 -Wall -Wextra -I machine/arm tests/test_menu_plane.c -o /tmp/tp && /tmp/tp
 * SPDX-License-Identifier: GPL-2.0-only */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define FRF_MENU_MODEL "Pi 3"
#define FRF_MENU_VERSION "x"
static int osd_value(int i) { (void)i; return 1; } static void osd_change(int i, int d) { (void)i; (void)d; }
static void osd_queue(int i, int d) { (void)i; (void)d; } static void osd_set_open(int on);
static void osd_info_text(int i, char *b) { sprintf(b, "x%d", i); } static int osd_rtg_screen(void);
static int osd_state_used(int s) { return s; } static const char *osd_state_text(int l) { return l ? "a" : "b"; }
static int osd_gw_busy(void) { return 0; } static void osd_gw_text(char *b) { *b = 0; } static void osd_mouse_text(char *b) { *b = 0; } static void osd_link_text(char *b) { *b = 0; }
static int hud_temp = 50, hud_fps = 50; static uint32_t hud_thr;
static int aga_disk_drive_present(int d) { return d; } static int aga_disk_drive_slot(int d) { return d; }
static int aga_disk_slot_available(int s) { return s; } static int aga_disk_slot_name(int s, char *b, int n) { (void)s; (void)n; *b = 0; return 0; }
#include "../machine/Emu68/include/frf_kick.h"
struct frf_kick frf_kick[FRF_KICKS] = { { "CaffeineOS", 0, 0 }, { "Kickstart 3.2.3", 0, 0 }, { "Kickstart 1.3", 0, 0 } };
int frf_kicks = 3, frf_kick_hooked = 1; volatile int frf_kick_now, frf_kick_next; volatile int frf_paused; static int holding;
static int frf_boot_holding(void) { return holding; } static const char *frf_boot_drive_name(int i) { static const char *const n[] = { "DH0", "Work", "UMSD0" }; return i < 0 || i > 2 ? "" : n[i]; }
#include "../machine/arm/frf_machine_set.h"
struct frf_machine frf_machine_next = { 0, 0, 2 }, frf_machine_now = { 0, 0, 2 }; volatile int frf_off; static int off_asked;
int frf_machine_pending(void) { return frf_machine_next.chipset != 0; } void frf_switch_off(int on) { off_asked = on ? 1 : -1; } static const char *osd_rate_note(void) { return 0; }
#include "frf_menu.h"
/* ---- the HVS */
#define DL_RAM_WORDS 4096
#define LIST_STRIDE 0xA0UL
#define DL_SPAN (LIST_STRIDE * 2 + 22)
#define LIST_END 0x80000000UL
#define CTL_VALID (1UL << 30)
#define CTL_WORDS(n) (((n) & 0x3f) << 24)
#define CTL_ALPHA_EXPAND (1UL << 12)
#define CTL_RGB_EXPAND (1UL << 11)
#define CTL_FORMAT(n) ((n) & 0x1f)
#define CTL_PIXEL_ORDER(n) (((n) & 3) << 13)
#define FMT_RGBA8888 7
#define ORDER_BGRA 1
#define ORDER_VC4_ARGB_BYTES 0
#define VC4_CTL_UNITY (1UL << 4)
#define VC4_POS0(x, y) (((x) & 0xfff) | (((y) & 0xfff) << 12) | (0xffUL << 24))
#define VC4_POS2(w, h) (((w) & 0xfff) | (((h) & 0xfff) << 16) | (2UL << 30))
#define POS0_X(n) (n)
#define POS0_Y(n) ((n) << 16)
#define POS2_ALPHA(n) (n)
#define POS2_H(n) ((n) << 16)
#define POS2_W(n) (n)
#define REG_DISPLIST1 1
#define REG_DISPLACT1 2
#define FRF_KERNEL_MAP 0ull
#define FRF_DSB() (void)0
static uint32_t ram[DL_RAM_WORDS], want, act, LIST_A = 0x500, LIST_B = 0x5A0, KERNEL_WORD = 0x640, backup[DL_SPAN], cur_list, aga_dl_free_len;
static int hvs_gen = 4, dl_borrowed, freewords = 1000, bad, armed;
static uint32_t disp_w = 1280, disp_h = 720;
static uint32_t reg_rd(int r) { return r == REG_DISPLIST1 ? want : act; }
static void reg_wr(int r, uint32_t v) { if (r == REG_DISPLIST1) want = v; }
static void dl_wr(uint32_t w, uint32_t v) {
    if (w < 0x500) bad = 1;                                      /* the card's memory */
    if (armed && act >= 0x500 && w >= act && w < act + LIST_STRIDE) bad = 2;   /* the list being walked */
    ram[w] = v; }
static uint32_t dl_peek(uint32_t w) { return ram[w]; }
static uint32_t list_len(uint32_t l) { uint32_t n = 0; for (;;) { uint32_t c = ram[l + n]; if (c == LIST_END) return n; uint32_t k = (c >> 24) & 0x3f; if (!(c & CTL_VALID) || !k || n + k > 0x70) return 0; n += k; } }
static void dl_survey(void) { aga_dl_free_len = freewords; }
static void dl_borrow(void) { if (dl_borrowed) return; memcpy(backup, ram + LIST_A, sizeof backup); dl_borrowed = 1; }
static void dl_return(void) { if (!dl_borrowed) return; if (act == LIST_A || act == LIST_B) bad = 3; memcpy(ram + LIST_A, backup, sizeof backup); dl_borrowed = 0; }
static int slow;
static int wait_latched(uint32_t l, uint32_t us) { (void)us; if (!slow) act = want; return act == l; }
static void hud_sample(void) {}
static void aga_diag_log(const char *s) { (void)s; }
static volatile uint32_t frf_osd_native_video_active; static int osd_seen;
static int menu_layer_on;
static uint32_t menu_layer(uint32_t o);
uintptr_t frf_menu_phys; uint32_t frf_menu_bytes = 8u << 20;
static long flushed;
void arm_flush_cache(uintptr_t a, uint32_t l) { flushed += l; if (a < frf_menu_phys || a + l > frf_menu_phys + frf_menu_bytes + 65536u) bad = 4; }
#include "frf_menu_plane.h"
static void osd_set_open(int on) { if (on && !frf_osd_native_video_active) return; osd_open = on; osd_calm(); }
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s (bad %d)\n", __LINE__, #x, bad); return 1; } } while (0)
static void card(uint32_t at, uint32_t mark, uint32_t ptr_x) {   /* a screen plane and the mouse pointer */
    uint32_t o = at; ram[o++] = CTL_VALID | CTL_WORDS(16); for (int i = 1; i < 16; i++) ram[o++] = mark + i;
    ram[o++] = CTL_VALID | CTL_WORDS(7); ram[o++] = ptr_x; for (int i = 2; i < 7; i++) ram[o++] = 0; ram[o++] = LIST_END; }
static void frame(void) { osd_watch(); rtg_idle(); act = want; }
static int shows(uint32_t mark) {                 /* the card's screen, the window, one pointer: ours */
    return list_len(act) == 16 + 7 + 7 && ram[act + 1] == mark + 1; }
int main(void)
{
    /* the plane's address has 30 bits: memory of our own low enough for the check */
    frf_menu_phys = (uintptr_t)aligned_alloc(4096, 10u << 20);
    card(0x10, 1000, 5); card(0x80, 2000, 6); want = act = 0x10; armed = 1;
    frame(); CHECK(frf_osd_native_video_active == 2 && want == 0x10 && !dl_borrowed);
    osd_show(-1); CHECK(osd_open);
    frame(); CHECK(act == LIST_A && list_len(act) == 30 && ram[act + 1] == 1001 && rtg_live() == 0x10 && osd_rtg_screen());
    uint32_t w = ram[act + 16 + 2];
    CHECK((w & 0xfff) == osd_pl_w && osd_pl_w == MW && osd_pl_h == 2 * MH);
    for (int i = 0; i < 200; i++) {
        card(0x10, 1000, (uint32_t)i); frame(); CHECK(shows(1000)); osd_mx = i * 7 % 1279; osd_my = i * 5 % 719; osd_win_dx = i * 9 - 900; osd_glass = i & 1; CHECK(osd_pl_x + osd_pl_w <= disp_w);
        if (i % 7 == 0) menu_step(1);
        if (i % 31 == 0) { menu_choose(); }
        if (!osd_open) osd_show(-1);
        CHECK(!bad);
    }
    /* the register not latched yet: nothing is touched */
    act = act == LIST_A ? LIST_B : LIST_A; uint32_t keep[LIST_STRIDE * 2]; memcpy(keep, ram + LIST_A, sizeof keep);
    rtg_idle(); CHECK(!memcmp(keep, ram + LIST_A, sizeof keep)); act = want;
    /* the card opens another screen */
    want = 0x80; CHECK(rtg_live() == 0x80); frame(); CHECK(ram[act + 1] == 2001 && rtgm_base == 0x80); frame(); CHECK(ram[act + 1] == 2001);
    /* closed: the card's list and my words as they were */
    osd_set_open(0); frame(); CHECK(want == 0x80 && act == 0x80 && !dl_borrowed && !rtgm_cur && !bad);
    for (uint32_t i = 0; i < DL_SPAN; i++) CHECK(ram[LIST_A + i] == 0);
    /* a slow latch: the words come back only when the HVS has left them */
    osd_show(2); frame(); CHECK(rtgm_cur); slow = 1; CHECK(!rtgm_release() && dl_borrowed && want == 0x80);
    rtg_idle(); CHECK(dl_borrowed && rtgm_pending); act = want; CHECK(rtgm_settle() && !dl_borrowed); slow = 0; osd_set_open(0);
    /* the monitor line over RTG */
    osd_glass = 0; osd_win_dx = 0; hud_on = 1; card(0x80, 2000, 77); frame(); CHECK(list_len(act) == 30 && ram[act + 17] == 77); CHECK(rtgm_cur && osd_pl_h == 2 * HUD_H && osd_pl_x + osd_pl_w == 1264); hud_on = 0; frame(); CHECK(want == 0x80 && !dl_borrowed);
    /* no room, no picture, a list that is not one: no menu, and no keys taken */
    /* no run of zeros, as after power-on: a place clear of the card's list, whose words come back */
    freewords = 100; osd_show(-1); for (uint32_t i = 0x500; i < DL_RAM_WORDS; i++) ram[i] = i * 77; card(0x80, 2000, 6); card(0x620, 3000, 9); want = act = 0x620;
    frame(); CHECK(osd_open && !osd_over_aga && rtgm_cur && act == LIST_A && LIST_A >= 0x640 && ram[act + 1] == 3001 && list_len(act) == 30 && !bad);
    osd_set_open(0); frame(); CHECK(want == 0x620 && !dl_borrowed); for (uint32_t i = 0x700; i < DL_RAM_WORDS; i++) CHECK(ram[i] == i * 77);
    memset(ram + 0x500, 0, sizeof ram - 0x500 * 4); want = act = 0x80; LIST_A = 0x500; LIST_B = 0x5A0; freewords = 1000;
    /* a list that is not one: the window goes to the Amiga's picture, open, with the reason */
    osd_show(-1); want = act = 0x300; frame(); CHECK(osd_open && osd_over_aga && osd_no_rtg_note() && frf_osd_native_video_active == 2 && want == 0x300); osd_set_open(0); osd_over_aga = 0; CHECK(!osd_no_rtg_note());
    /* a driver that sets its own list again before every frame: mine is never walked, so the window moves over */
    want = act = 0x80; osd_show(-1); int k = 0; while (!osd_over_aga && ++k < 40) { osd_watch(); rtg_idle(); want = act = 0x80; }
    CHECK(k > 10 && k < 20 && osd_open && osd_no_rtg_note()); osd_set_open(0); frame(); osd_over_aga = 0; CHECK(!dl_borrowed);
    osd_show(-1); for (int i = 0; i < 100; i++) frame(); CHECK(!osd_over_aga && rtgm_cur); osd_set_open(0); frame();
    /* sizes */
    want = act = 0x10; uint32_t dw[] = { 720, 1024, 1280, 1920, 1920, 640 }, dh[] = { 576, 768, 1024, 1080, 1200, 480 };
    for (int i = 0; i < 6; i++) { disp_w = dw[i]; disp_h = dh[i]; frame(); osd_show(-1); frame(); CHECK(rtgm_cur && osd_pl_x + osd_pl_w <= disp_w && osd_pl_y + osd_pl_h <= disp_h);
        printf("%ux%u: menu %ux%u at %u,%u\n", disp_w, disp_h, osd_pl_w, osd_pl_h, osd_pl_x, osd_pl_y); osd_set_open(0); frame(); }
    /* what is on screen is what was drawn, pixel by pixel, whatever changed */
    disp_w = 1280; disp_h = 720; frame(); osd_show(-1); long wrote = 0, all = 0;
    for (int i = 0; i < 300; i++) {
        if (i % 3 == 0) menu_step(1);
        if (i % 50 == 7) menu_choose();
        if (i % 50 == 40) menu_leave();
        if (!osd_open) osd_show(-1);
        osd_dirty = 1; flushed = 0; frame(); wrote += flushed; all += MW * MH * 8;
        const uint32_t *d = (const uint32_t *)layer_phys(layer_front);
        for (int y = 0; y < 2 * MH; y++) for (int x = 0; x < MW; x++) CHECK(d[y * MW + x] == cv_rgb[layer_ink[y / 2 * MW + x]]);
    }
    printf("written: %ld%% of drawing it whole each time\n", wrote * 100 / all);
    CHECK(!bad); puts("menu over RTG: all checks passed"); return 0;
}
