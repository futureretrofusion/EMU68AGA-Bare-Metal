/* Every page of the menu as a picture, and a walk through it with made-up values.
 * gcc -O1 -Wall -Wextra -I machine/arm tests/menu_preview.c -o /tmp/menu && /tmp/menu <outdir> <kickstart, last 512 KB used>
 * SPDX-License-Identifier: GPL-2.0-only */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define FRF_MENU_MODEL "Raspberry Pi 3"
#define FRF_MENU_VERSION "1.128-Pi3 RC48"
volatile int frf_usb_now, frf_usb_next, frf_ppc_next = 1; int frf_usb_pending(void) { return 0; } int frf_ppc_on(void) { return 1; } int frf_ppc_pending(void) { return 0; }
static const char *frf_bt_text(int r) { return r ? "None" : "Ready"; } static int frf_bt_pairing(void) { return 0; }
const char *frf_lend_text(void) { return 0; }
uint32_t frf_msc_unit_sectors(unsigned i) { return i ? 0 : 156301488u; } unsigned frf_msc_mounted(void) { return 11; }
static int osd_value(int item); static void osd_change(int item, int dir);
static void osd_queue(int item, int dir); static void osd_set_open(int on);
static void osd_info_text(int item, char *b); static int osd_rtg_screen(void);
static int osd_state_used(int s); static const char *osd_state_text(int load);
static int gw_busy; static int osd_gw_busy(void) { return gw_busy; }
static void osd_link_text(char *p) { strcpy(p, "lost 0 late 0 twice 0 gap 1"); }
static void osd_mouse_text(char *b) { strcpy(b, "03F0:4D41  left 9999 right 9999"); }
static void osd_gw_text(char *b) { strcpy(b, gw_busy ? "Reading 160 of 160, 1760 bad" : "Written, but does not read back"); }
static int hud_temp = 52, hud_fps = 50; static uint32_t hud_thr;
static int in_drive[2] = { 2, 0 };
static int aga_disk_drive_present(int d) { return in_drive[d] != 0; }
static int aga_disk_drive_slot(int d) { return in_drive[d]; }
static int aga_disk_slot_available(int s) { return s >= 0 && s < 3; }
static int aga_disk_slot_name(int s, char *b, int n) { if (s < 0 || s > 2) return *b = 0; static const char *const k[] = { "Workbench3.1", "Turrican II", "" }; snprintf(b, n, "%s", k[s]); return b[0] != 0; }
#include "../machine/Emu68/include/frf_kick.h"
struct frf_kick frf_kick[FRF_KICKS] = { { "CaffeineOS", 0, 0 }, { "Kickstart 3.2.3", 0, 0 }, { "Kickstart 1.3", 0, 0 } };
int frf_kicks = 3, frf_kick_hooked = 1; volatile int frf_kick_now, frf_kick_next; volatile int frf_paused; static int holding;
static int frf_boot_holding(void) { return holding; } static const char *frf_boot_drive_name(int i) { static const char *const n[] = { "DH0", "Work", "UMSD0" }; return i < 0 || i > 2 ? "" : n[i]; }
#include "../machine/arm/frf_machine_set.h"
struct frf_machine frf_machine_next = { 0, 0, 2 }, frf_machine_now = { 0, 0, 2 }; volatile int frf_off; static int off_asked;
int frf_machine_pending(void) { return frf_machine_next.chipset != 0; } void frf_switch_off(int on) { off_asked = on ? 1 : -1; } static const char *osd_rate_note(void) { return 0; }
#include "frf_menu.h"
/* a USB drive of made-up files */
struct frf_files frf_files; static int fq, fi;
const char *frf_files_error_text(int e) { return e ? "No USB stick found. Plug one in." : 0; }
int frf_files_ask(int q, uint32_t i, uint8_t *im) { (void)im; if (frf_files.busy) return 0; fq = q; fi = (int)i; frf_files.asked = (uint8_t)q; frf_files.busy = 1; return 1; }
static void fdone(int n, int depth, const char *path, int err)
{
    frf_files.busy = 0; frf_files.n = n; frf_files.depth = depth; frf_files.volumes = 1; frf_files.error = (uint8_t)err; strcpy(frf_files.path, path);
    for (int i = 0; i < n; i++) { struct frf_file *f = &frf_files.f[i]; f->kind = i < 3 ? FK_DIR : FK_ADF; f->size = i == 7 ? 1802240 : 901120;
        if (i < 3) sprintf(f->name, "Games %c-%c", 'A' + i * 8, 'H' + i * 8); else if (i == 5) strcpy(f->name, "Turrican II - The Fi~w Arts)(Disk 1 of 2)[cr FLT][t +5]x2"); else sprintf(f->name, "Monkey Island Disk %d", i - 2); }
    fl_service(0);
}
static const char *osd_no_rtg_note(void) { return 0; }
__typeof__(frf_midi_link) frf_midi_link;
static const char *set_note(void) { return set_shown ? "Saved. Kept when the power is off." : 0; }
static void alerts_text(int row, char *b, int m) { static const char *const t[5] = { "01000009  memory freed twice, 2 times", "by Background CLI: iGame", "00F81234 08123456 08123456 08123456 08123456 08123456 08123456", "08123456 08123456", "" }; (void)m; strcpy(b, row < 0 ? "2, last 01000009  >" : row < 10 ? t[row % 5] : ""); }
static int val[OI_N], changed, rtg, queued;
static int osd_value(int i) { return i == OI_SS_SLOT ? osd_ss_slot : i == OI_DRIVE ? osd_drive : i == OI_HUD ? hud_on : i == OI_OPENWITH ? osd_mode : val[i]; }
static void osd_change(int i, int d) { changed = i; val[i] += d; if (i == OI_DRIVE) osd_drive ^= 1; }
static void osd_queue(int i, int d) { queued++; osd_change(i, d); }
static void osd_set_open(int on) { osd_open = on; osd_press = 0; osd_calm(); }
static int osd_rtg_screen(void) { return rtg; }
static int osd_state_used(int s) { return s == 0; }
static const char *osd_state_text(int load) { return load ? "NO WHDLOAD GAME" : "SAVED"; }
static void osd_info_text(int i, char *b) {
    static const char *const t[] = { "Raspberry Pi 3", "68040 JIT", "AGA, 2 MB chip RAM", "Workbench (RTG)", "1280x720", "1200 MHz", "52 C", "OK" };
    strcpy(b, t[i - OI_I_MACHINE]); }
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
static const char *dir;
static uint8_t ink[MW * MH] __attribute__((aligned(8)));
static void shot(const char *name) {
    const struct canvas k = { ink, MW, MH };
    memset(ink, 255, sizeof ink); osd_draw(&k);
    for (int i = 0; i < MW * MH; i++) if (ink[i] == 255) { printf("hole in %s at %d,%d\n", name, i % MW, i / MW); exit(1); }
    if (dir) { char p[200]; snprintf(p, sizeof p, "%s/%s.ppm", dir, name); FILE *o = fopen(p, "wb"); static uint32_t two[2][MW];
        fprintf(o, "P6 %d %d 255\n", MW, 2 * MH);
        for (int y = 0; y < MH; y++) { cv_expand(ink + y * MW, MW, two[0], MW, 1, 2);
            for (int i = 0; i < 2 * MW; i++) { uint32_t c = two[i / MW][i % MW]; fputc(c >> 16, o); fputc(c >> 8, o); fputc(c, o); } }
        fclose(o); }
}
int main(int c, char **v) {
    dir = c > 1 ? v[1] : 0;
    if (c > 2) { static uint8_t rom[0x80000]; FILE *r = fopen(v[2], "rb"); fseek(r, -0x80000, SEEK_END); CHECK(fread(rom, 1, sizeof rom, r) == sizeof rom); fclose(r); CHECK(osd_font_from_rom(rom, 0xf80000, sizeof rom)); }
    val[OI_SCAN] = 50; val[OI_LOOK] = 1;
    /* about */
    for (int p = 0; p < ABOUT_PAGES; p++) for (int i = 0; i < ABOUT_LINES; i++) CHECK(!about_text[p][i] || strlen(about_text[p][i]) <= (MW - 2 * LX - 20) / 8);
    osd_show(-1); osd_row = 0; menu_step(-1); CHECK(menu_item() == OI_ABOUT); menu_choose(); CHECK(osd_help == 2); shot("about1");
    for (int p = 2; p <= ABOUT_PAGES; p++) { char b[12]; snprintf(b, sizeof b, "about%d", p); menu_step(1); CHECK(osd_help == p + 1); shot(b); }
    menu_choose(); CHECK(!osd_help && osd_open); menu_leave(); osd_level = 0;
    osd_show(0); osd_help = HELP_ALERTS; shot("alerts"); osd_help = 0; osd_level = 0;
    osd_show(-1); osd_row = 8; CHECK(menu_item() == OI_SETSAVE); set_shown = 1; shot("save"); osd_show(OSD_CAT_START); shot("start0"); osd_calm(); menu_leave(); osd_level = 0;
    if (c > 3) return 0;
    static const char *const nm[] = { "system", "startup", "display", "drives", "floppy", "states", "sound", "menu" };
    osd_show(-1); shot("top");
    for (int k = 0; k < OSD_NCAT; k++) { rtg = k == 2; osd_show(k); osd_row = k == 2 ? 3 : 0; shot(nm[k]); }
    osd_show(-1); osd_row = 9; menu_choose(); CHECK(osd_confirm == OI_ACT_RESET && !changed); shot("reset");
    menu_step(1); CHECK(!osd_confirm); menu_step(-1); menu_choose(); menu_choose(); CHECK(changed == OI_ACT_RESET);
    osd_show(-1); osd_row = 12; menu_choose(); CHECK(osd_help); osd_press = 0; shot("help"); menu_leave(); CHECK(!osd_help && osd_open); menu_leave(); CHECK(!osd_open);
    /* in, change, out: back on the area it came from */
    osd_show(-1); osd_row = 0; menu_step(2); menu_adjust(1); CHECK(osd_level && osd_cat_row == 2 && menu_item() == OI_SCAN);
    menu_step(-1); CHECK(menu_item() == OI_SAVE); menu_step(1); menu_adjust(-1); CHECK(val[OI_SCAN] == 49 && osd_level);
    menu_leave(); CHECK(!osd_level && osd_row == 2 && osd_open);
    osd_show(3); menu_adjust(1); CHECK(osd_drive == 1); menu_step(1); menu_adjust(-1); CHECK(!osd_level);
    osd_show(3); menu_step(3); menu_choose(); CHECK(changed == OI_DISK2);
    osd_show(0); changed = -1; menu_choose(); menu_adjust(1); CHECK(changed == -1);
    osd_by_pad = 1; osd_show(6); menu_adjust(1); CHECK(queued == 1 && changed == OI_HDMI_VOLUME); osd_by_pad = 0;
    for (int i = 0; i < OI_N; i++) { char b[80]; for (int x = -1; x < 9; x++) { val[i] = x; osd_value_text(i, b); CHECK(strlen(b) < 60); } }
    { const struct canvas k = { ink, HUD_W, HUD_H }; hud_draw(&k); int n = 0; for (int i = 0; i < HUD_W * HUD_H; i++) n += ink[i] == PEN_GREEN; CHECK(n > 50); }
    /* writing a real floppy asks first, by key and by mouse; Stop does not */
    osd_show(4); changed = -1; menu_choose(); CHECK(changed == -1); menu_step(-1); CHECK(menu_item() == OI_GW_WRITE);
    menu_choose(); CHECK(changed == -1 && osd_confirm == OI_GW_WRITE); shot("floppy_write"); menu_step(-1); CHECK(!osd_confirm); menu_step(1);
    menu_choose(); menu_choose(); CHECK(changed == OI_GW_WRITE && !osd_confirm); changed = -1;
    gw_busy = 1; shot("floppy_busy"); menu_choose(); CHECK(changed == OI_GW_WRITE); gw_busy = 0; changed = -1;
    osd_show(4); osd_mouse_down(GX + 20, LY + 4 * RSTEP + 5); osd_mouse_up(GX + 20, LY + 4 * RSTEP + 5); CHECK(changed == -1 && osd_confirm == OI_GW_WRITE);
    osd_mouse_down(GX + 20, LY + 4 * RSTEP + 5); osd_mouse_up(GX + 20, LY + 4 * RSTEP + 5); CHECK(changed == OI_GW_WRITE);
    /* the mouse: every gadget answers where it is drawn */
    osd_show(-1);
#define CLICK(x, y) (osd_mouse_down(x, y), osd_mouse_up(x, y))
    CLICK(LX + 20, LY + 2 + 4 * LROW + 5); CHECK(osd_cat_row == 4 && !osd_level && osd_row == 4);
    CLICK(LX + 20, LY + 2 + 2 * LROW + 5); val[OI_SHAPE] = 0; CLICK(GX + 100, LY + RSTEP + 5); CHECK(val[OI_SHAPE] == 1 && osd_level && osd_row == 1);
    val[OI_BRIGHT] = 0; osd_mouse_down(GX + SW - 10, LY + 6 * RSTEP + 5); CHECK(val[OI_BRIGHT] == 4); osd_mouse_drag(GX + 2, 0); CHECK(val[OI_BRIGHT] == 0); osd_mouse_drag(-50, 0); osd_mouse_up(0, 200); CHECK(val[OI_BRIGHT] == 0 && !osd_press);
    changed = -1; osd_mouse_down(GX + 5, LY + RSTEP + 5); osd_mouse_up(5, 200); CHECK(changed == -1);
    CLICK(LX + 20, BY + BSTEP + 5); CHECK(osd_confirm == OI_ACT_RESET && changed == -1); CLICK(LX + 20, BY + BSTEP + 5); CHECK(changed == OI_ACT_RESET);
    changed = -1; osd_calm(); CLICK(LX + 20, BY + BSTEP + 5); CLICK(LX + 20, BY + 2*BSTEP + 5); CHECK(osd_confirm == OI_ACT_REBOOT && changed == -1);
    CLICK(LX + 20, BY + 4 * BSTEP + 5); CHECK(osd_help); CLICK(200, 100); CHECK(!osd_help);
    CLICK(MW - 5, 5); CHECK(osd_glass); CLICK(MW - 5, 5); CHECK(!osd_glass); CLICK(5, 5); CHECK(!osd_open);
    /* start-up, pause, switching off */
    osd_show(OSD_CAT_START); for (int i = OI_KICK; i <= OI_START; i++) val[i] = 0; shot("start"); for (int i = 0; i < 5; i++) { changed = -1; menu_adjust(1); CHECK(changed == OI_KICK + i); menu_step(1); }
    val[OI_CHIPSET] = 2; val[OI_VIDEO] = 1; val[OI_CHIPRAM] = 0; val[OI_KICK] = 2; val[OI_FIRST] = 1; frf_machine_next.chipset = 2; shot("start_ocs"); frf_machine_next.chipset = 0;
    holding = 1; shot("start_hold"); menu_choose(); CHECK(changed == OI_START); holding = 0; frf_kicks = 0; osd_show(OSD_CAT_START); shot("start_one"); frf_kicks = 3;
    CLICK(LX + 20, BY + 5); CHECK(changed == OI_ACT_PAUSE); frf_paused = 1; shot("paused"); { const struct canvas k = { ink, HUD_W, HUD_H }; hud_draw(&k); int n = 0; for (int i = 0; i < HUD_W * HUD_H; i++) n += ink[i] == PEN_YELLOW; CHECK(n > 50); } frf_paused = 0;
    CLICK(LX + 20, BY + 3 * BSTEP + 5); CHECK(osd_confirm == OI_ACT_OFF); shot("off_ask"); CLICK(LX + 20, BY + 3 * BSTEP + 5); CHECK(changed == OI_ACT_OFF);
    frf_off = 1; shot("off1"); menu_choose(); menu_step(1); menu_adjust(1); CHECK(!off_asked); menu_leave(); CHECK(off_asked == -1 && osd_open); frf_off = 2; shot("off2"); menu_choose(); CHECK(off_asked == 1); frf_off = 3; shot("off3"); CLICK(200, 100); frf_off = 0;
    /* the files */
    { char b[40]; fl_short(b, "Turrican II - The Final Fight (Disk 1 of 2)[cr]", 25); CHECK(!strcmp(b, "Turrican II - The ~Disk 1")); fl_short(b, "Lotus", 25); CHECK(!strcmp(b, "Lotus"));
      fl_short(b, "A very long name of a demo by someone", 25); CHECK(strlen(b) == 25); fl_short(b, "X Disk 12 and a lot of other text", 25); CHECK(!strcmp(b, "X ~Disk 12")); }
    osd_show(3); menu_step(1); menu_choose(); CHECK(fl_open && fq == FQ_SCAN); shot("files_reading"); menu_choose(); menu_step(1); CHECK(fl_row == 0);
    fdone(0, 0, "", FE_NO_DRIVE); shot("files_none"); fq = 0; menu_choose(); CHECK(fq == FQ_SCAN);
    fdone(40, 1, "USB 1 / ADF", 0); CHECK(!fl_row); menu_step(-1); CHECK(fl_row == 39 && fl_top == 40 - FL_ROWS); menu_step(1); CHECK(!fl_row && !fl_top);
    menu_adjust(1); CHECK(fl_row == 12); menu_step(1); CHECK(fl_row == 13 && fl_top == 1); menu_adjust(-1); menu_adjust(-1); menu_step(5); shot("files");
    fl_row = 2; menu_choose(); CHECK(fq == FQ_ENTER && fi == 2); fdone(1, 2, "USB 1 / ADF / Games Q-X", 0); CHECK(!fl_row); fl_parent(); CHECK(fq == FQ_UP); fdone(40, 1, "USB 1 / ADF", 0); CHECK(fl_row == 2);
    changed = -1; CLICK(LX + 40, FL_Y + 2 + 5 * LROW + 3); CHECK(changed == OI_FILE && fl_row == 5 && fl_open);
    frf_files.asked = FQ_LOAD; frf_files.busy = 1; frf_files.done = 400000; shot("files_loading"); frf_files.busy = 0; CHECK(fl_service(2) && fl_msg && fl_open); shot("files_unsaved");
    CLICK(FL_SX + 5, FL_Y + FL_H - 4); CHECK(fl_top == 1 && !fl_msg == 0); CLICK(FL_SX + 5, FL_Y + 4); CHECK(!fl_top);
    osd_mouse_down(FL_SX + 5, FL_Y + 60); osd_mouse_drag(0, 500); CHECK(fl_top == 27 && fl_row == 27); shot("files_end"); osd_mouse_drag(0, -9); CHECK(!fl_top && fl_row == 12); osd_mouse_up(0, 0);
    fq = 0; frf_files.media++; fl_service(0); CHECK(fq == FQ_SCAN); fdone(4, 1, "USB 1 / ADF", 0); CLICK(LX + 5, FL_BY + 4); CHECK(fq == FQ_UP); fdone(4, 0, "USB 1", 0); fq = 0; CLICK(LX + 5, FL_BY + 4); CHECK(!fq && fl_open);
    fl_service(1); CHECK(!fl_open && osd_level && menu_item() == OI_DRIVE); osd_row = 1; fq = 0; menu_choose(); CHECK(fl_open && !fq); CLICK(LX + FL_BW + 20, FL_BY + 4); CHECK(!fl_open && osd_open);
    menu_choose(); menu_leave(); CHECK(!fl_open && osd_level); menu_choose(); osd_set_open(0);
    { int n = 0; for (int y = 0; y < PTR_N; y++) for (int x = 0; x < PTR_W; x++) n += osd_ptr_pixel(x, y) != 0; CHECK(n > 40); }
    puts("menu: all checks passed"); return 0;
}
