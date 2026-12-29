/* The menu's settings, kept over switching the power off. SPDX-License-Identifier: GPL-2.0-only
 * Included by aga_hvs.c.
 * They are a block of 512 bytes in the kernel's own file: the Pi's firmware loads it with the kernel, so they are there
 * before anything else runs and need no line in config.txt. Saving puts a new block into the USB board's shared memory,
 * and a small AmigaOS task (amiga/usbmass/settings.c) writes it into the file with AmigaOS's own SD driver.
 * "frf.settings=off" in cmdline.txt: they are not used. */
#include "../Emu68/src/frf_usb/frf_usb_mass.h"
#define SET_LAYOUT 1u
struct set_data {
    uint32_t layout, ips;
    char kick[28], first[32];
    int8_t chipset, video, chip, neptune, ppc;
    int8_t scan, shape, mask, look, size, scale, bright, gamma, flicker, soft_h, soft_v, rgblock, hud;
    int8_t volume, openwith, interp, gw_unit;
    uint8_t bt[192];
};
struct set_block {
    char id[64];                                 /* what the file is recognised by */
    uint32_t len, sum;                           /* len 0: nothing saved */
    struct set_data d;
    uint8_t rest[512 - 64 - 8 - sizeof(struct set_data)];
};
_Static_assert(sizeof(struct set_block) == 512, "one block of the card");
static const volatile struct set_block set_file __attribute__((section(".data.frfset"), aligned(512), used)) =
    { .id = "FRF-EMU68AGA-SETTINGS-1 " FRF_MENU_VERSION };
extern uint8_t __bootstrap_start[];
extern volatile struct frf_um_shared *frf_um_host;

static struct set_data set_now;                  /* what was read at power-on */
static int set_have;
static volatile uint32_t set_asked;              /* 0: not saved since power-on */
static volatile int set_empty;                   /* the last one was "forget them" */
static uint64_t set_when;

static uint32_t set_sum(const struct set_data *d)
{
    const uint8_t *p = (const uint8_t *)d; uint32_t s = 2166136261u;
    for (unsigned i = 0; i < sizeof *d; i++) s = (s ^ p[i]) * 16777619u;
    return s;
}
static int set_in(int v, int lo, int hi, int other) { return v >= lo && v <= hi ? v : other; }
/* start.c, when cmdline.txt has been read and before anything is built from these */
void frf_settings_early(int off)
{
    extern volatile int frf_usb_next;
    const volatile uint8_t *from = (const volatile uint8_t *)&set_file.d; uint8_t *to = (uint8_t *)&set_now;
    if (off || set_file.len != sizeof set_now) return;
    for (unsigned i = 0; i < sizeof set_now; i++) to[i] = from[i];
    if (set_now.layout != SET_LAYOUT || set_sum(&set_now) != set_file.sum) return;
    set_now.kick[27] = set_now.first[31] = 0;
    set_have = 1;
    frf_machine_next.chipset = set_in(set_now.chipset, 0, 2, 0);
    frf_machine_next.video = set_in(set_now.video, 0, 2, 0);
    frf_machine_next.chip = set_in(set_now.chip, 0, 2, 2);
    frf_usb_next = set_now.neptune == 1;
    frf_ppc_next = set_now.ppc != 0;
    frf_cpu_interpreter = (uint8_t)set_in(set_now.interp, 0, 2, 0);
    frf_cpu_speed_ips = set_now.ips;
    frf_boot_set_first(set_now.first);
}
const char *frf_settings_kick(void) { return set_have ? set_now.kick : ""; }
const uint8_t *frf_settings_bt(void) { return set_have ? set_now.bt : 0; }
/* when the picture is up; and once more after a start-up script has set its own with agaboot, unless the menu was used */
static volatile int set_phase, set_touched;      /* 0 nothing yet, 1 in, 2 somebody changed it, 3 in again */
static uint64_t set_seen;
static int set_differs(void)
{
    const struct set_data *d = &set_now;
    return d->scan != osd_value(OI_SCAN) || d->shape != osd_value(OI_SHAPE) || d->mask != osd_value(OI_MASK) || d->look != osd_value(OI_LOOK) ||
           d->size != osd_value(OI_SIZE) || d->scale != osd_value(OI_SCALE) || d->bright != osd_value(OI_BRIGHT) || d->gamma != osd_value(OI_GAMMA) ||
           d->flicker != osd_value(OI_FLICKER) || d->volume != osd_value(OI_HDMI_VOLUME);
}
static void set_picture(void)
{
    const struct set_data *d = &set_now;
    uint64_t f, now;
    if (set_phase == 3 || !set_have) return;
    now = mbox_now();
    __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
    if (set_phase == 1) {
        if (set_touched || now - set_seen > 180 * f) { set_phase = 3; return; }
        if (set_differs()) { set_phase = 2; set_seen = now; }
        return;
    }
    if (set_phase == 2 && now - set_seen < 2 * f) return;
    set_phase = set_phase ? 3 : 1;
    set_seen = now;
    aga_video_scan_select(0);
    aga_video_scan_value(set_in(d->scan, 0, 100, 0));
    aga_video_set_scan_shape(set_in(d->shape, 0, 5, 0));
    aga_video_set_mask(set_in(d->mask, 0, 4, 0));
    aga_video_set_look(set_in(d->look, 0, 2, 1));
    aga_video_set_zoom(set_in(d->size, 0, 4, 0));
    aga_video_set_scale(set_in(d->scale, 0, 7, 0));
    aga_video_set_soft(0, set_in(d->soft_h, 0, 100, 0));
    aga_video_set_soft(1, set_in(d->soft_v, 0, 100, 0));
    aga_brightness(set_in(d->bright, 0, 4, 0));
    aga_gamma(set_in(d->gamma, 0, 2, 0));
    aga_flickerfix(d->flicker == 1);
    aga_hdmi_volume(set_in(d->volume, -1, 4, 0));
    rgb_lock = d->rgblock == 1;
    hud_on = d->hud == 1;
    osd_mode = set_in(d->openwith, 1, 3, 2);
    gw_unit = set_in(d->gw_unit, 0, 4, 0);
    kprintf("[SETTINGS] taken from the kernel's file\n");
}
static struct frf_um_save *set_board(void)
{
    volatile struct frf_um_shared *s = __atomic_load_n(&frf_um_host, __ATOMIC_ACQUIRE);
    return s ? (struct frf_um_save *)((uintptr_t)s + FRF_UM_SAVE_OFFSET) : 0;
}
static void set_save(int empty)
{
    static struct set_block b;
    static uint32_t turn;
    struct frf_um_save *w = set_board();
    struct set_data *d = &b.d;
    const char *s;
    int i;
    set_shown = 1; set_empty = empty;
    set_when = mbox_now();
    if (set_asked && w && w->magic == FRF_UM_SAVE_MAGIC && w->done != w->ask && w->ask == set_asked) return;   /* still at it */
    for (i = 0; i < (int)sizeof b; i++) ((uint8_t *)&b)[i] = 0;
    for (i = 0; i < 64; i++) b.id[i] = set_file.id[i];
    if (!empty) {
        d->layout = SET_LAYOUT; d->ips = frf_cpu_speed_ips;
        if (frf_kicks) for (s = frf_kick[frf_kick_next].name, i = 0; i < 27 && s[i]; i++) d->kick[i] = s[i];
        else for (i = 0; i < 27; i++) d->kick[i] = set_now.kick[i];
        for (s = frf_boot_first(), i = 0; i < 31 && s[i]; i++) d->first[i] = s[i];
        d->chipset = (int8_t)frf_machine_next.chipset; d->video = (int8_t)frf_machine_next.video; d->chip = (int8_t)frf_machine_next.chip;
        d->neptune = (int8_t)!!frf_usb_next; d->ppc = (int8_t)!!frf_ppc_next;
        d->scan = (int8_t)osd_value(OI_SCAN); d->shape = (int8_t)osd_value(OI_SHAPE); d->mask = (int8_t)osd_value(OI_MASK);
        d->look = (int8_t)osd_value(OI_LOOK); d->size = (int8_t)osd_value(OI_SIZE); d->scale = (int8_t)osd_value(OI_SCALE);
        d->bright = (int8_t)osd_value(OI_BRIGHT); d->gamma = (int8_t)osd_value(OI_GAMMA); d->flicker = (int8_t)osd_value(OI_FLICKER);
        d->soft_h = (int8_t)osd_value(OI_SOFT_H); d->soft_v = (int8_t)osd_value(OI_SOFT_V);
        d->rgblock = (int8_t)rgb_lock; d->hud = (int8_t)hud_on;
        d->volume = (int8_t)osd_value(OI_HDMI_VOLUME); d->openwith = (int8_t)osd_mode; d->interp = (int8_t)frf_cpu_interpreter;
        d->gw_unit = (int8_t)gw_unit;
        frf_bt_keep(d->bt, sizeof d->bt);
        b.len = sizeof *d; b.sum = set_sum(d);
    }
    if (!w) { set_asked = 0; return; }
    w->magic = 0;
    __asm__ volatile("dmb ish" ::: "memory");
    for (i = 0; i < 512; i++) w->block[i] = ((const uint8_t *)&b)[i];
    w->offset = (uint32_t)((uintptr_t)&set_file - (uintptr_t)__bootstrap_start);
    w->done = turn; w->result = 0;
    if (!++turn) turn = 1;
    w->ask = turn;
    __asm__ volatile("dmb ish" ::: "memory");
    w->magic = FRF_UM_SAVE_MAGIC;
    __asm__ volatile("dsb ish" ::: "memory");
    set_asked = turn;
}
/* ---- the alerts AmigaOS has shown: three at a time, five lines each ---- */
static const char *alert_name(uint32_t n)
{
    static const struct { uint32_t n; const char *s; } k[] = {
        { 0x01000001, "exception vector changed" }, { 0x01000002, "exec's base changed" }, { 0x01000003, "library checksum wrong" },
        { 0x01000005, "memory list damaged" }, { 0x01000008, "semaphore damaged" }, { 0x01000009, "memory freed twice" },
        { 0x0100000b, "I/O request used twice" }, { 0x0100000c, "memory list insane" }, { 0x0100000d, "I/O after close" },
        { 0x0100000e, "stack out of bounds" }, { 0x0100000f, "freed at a wrong address" }, { 0x01000010, "bad semaphore" } };
    if (n == 0x8000000au) return "line A code";
    if (n == 0x8000000bu) return "line F code";
    if ((n & 0x7fffffffu) - 2u < 9u) return "68k exception";
    for (unsigned i = 0; i < sizeof k / sizeof *k; i++) if ((n & 0x7fffffffu) == k[i].n) return k[i].s;
    return "";
}
static char *alert_hex(char *p, uint32_t v) { for (int i = 28; i >= 0; i -= 4) *p++ = "0123456789ABCDEF"[v >> i & 15]; *p = 0; return p; }
static void alerts_text(int row, char *buf, int max)
{
    volatile struct frf_um_shared *s = __atomic_load_n(&frf_um_host, __ATOMIC_ACQUIRE);
    const struct frf_um_alerts *w = s ? (const struct frf_um_alerts *)((uintptr_t)s + FRF_UM_ALERT_OFFSET) : 0;
    uint32_t n = w && w->magic == FRF_UM_ALERT_MAGIC ? w->count : 0, k;
    char *p = buf;
    *p = 0;
    if (!n) {
        if (row <= 0) osd_cat(buf, w && w->magic == FRF_UM_ALERT_MAGIC ? "None since the last reset" : "Not listening");
        return;
    }
    if (row < 0) { p = osd_num(p, (int)n); p = osd_cat(p, ", last "); p = alert_hex(p, w->a[(n - 1) % FRF_ALERTS].num); osd_cat(p, "  >"); return; }
    k = (uint32_t)row / 5u;
    if (k >= n) return;
    const struct frf_um_alert *a = &w->a[(n - 1 - k) % FRF_ALERTS];
    int from = 0, to = 0;
    switch (row % 5) {
    case 0: p = alert_hex(p, a->num); p = osd_cat(p, "  "); p = osd_cat(p, alert_name(a->num)); if (a->times > 1) { p = osd_cat(p, ", "); p = osd_num(p, (int)a->times); osd_cat(p, " times"); } return;
    case 1: {
        char t[29]; int i;
        for (i = 0; i < 27 && a->name[i]; i++) t[i] = a->name[i];
        t[i] = 0; p = osd_cat(p, "by "); p = osd_cat(p, t);
        for (i = 0; i < 27 && a->cmd[i]; i++) t[i] = a->cmd[i];
        t[i] = 0; if (i) { p = osd_cat(p, ": "); osd_cat(p, t); }
        return; }
    case 2: from = 0; to = 7; break;
    case 3: from = 7; to = 14; break;
    default: return;
    }
    for (; from < to && a->pc[from] && p - buf + 9 < max; from++) { p = alert_hex(p, a->pc[from]); *p++ = ' '; *p = 0; }
}
static const char *set_note(void)
{
    struct frf_um_save *w = set_board();
    uint64_t f;
    if (!set_shown) return 0;
    if (!w || w->magic != FRF_UM_SAVE_MAGIC || w->ask != set_asked) return "Not saved. Try again when AmigaOS is running.";
    if (w->done != w->ask) {
        __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
        return mbox_now() - set_when < 4 * f ? "Saving to the SD card..." : "Waits for AmigaOS: saved when the game ends.";
    }
    switch (w->result) {
    case FRF_SAVE_OK:      return set_empty ? "Standard settings from the next power-on." : "Saved. Kept when the power is off.";
    case FRF_SAVE_LOCKED:  return "Not saved: config.txt needs sdhc,unit0=rw";
    case FRF_SAVE_NO_FILE: return "Not saved: this kernel is not on the card.";
    case FRF_SAVE_NO_CARD: return "Not saved: no way to the SD card.";
    }
    return "Not saved: the SD card gave an error.";
}
