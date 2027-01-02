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
    int8_t gpio_joy;                             /* in what was padding: older settings stay good */
};
_Static_assert(sizeof(struct set_data) == 284, "the size in the files that are out there");
struct set_more { uint32_t id, sum, ro[8]; };     /* hard disk files that are write-protected, by their names' sums; in what was `rest` */
#define SET_MORE 0x46525231u
struct set_block {
    char id[64];                                 /* what the file is recognised by */
    uint32_t len, sum;                           /* len 0: nothing saved */
    struct set_data d;
    struct set_more m;
    uint8_t rest[512 - 64 - 8 - sizeof(struct set_data) - sizeof(struct set_more)];
};
_Static_assert(sizeof(struct set_block) == 512, "one block of the card");
static const volatile struct set_block set_file __attribute__((section(".data.frfset"), aligned(512), used)) =
    { .id = "FRF-EMU68AGA-SETTINGS-1 " FRF_MENU_VERSION };
/* ---- and the picture of single WHDLoad games: eight more blocks of the same kind, 22 games in each. A game is known by
 * its slave's header (frf_snap_find.h). ---- */
#define GAME_BLOCKS 8
#define GAME_EACH   22
#define PIC_N       12
struct game_pic { uint32_t ident; int8_t v[PIC_N]; uint32_t stamp; };       /* ident 0: free */
struct game_block { char id[64]; uint32_t len, sum; struct game_pic g[GAME_EACH]; };
_Static_assert(sizeof(struct game_block) == 512, "one block of the card");
#define GB(n) { .id = "FRF-EMU68AGA-GAMES-1 " #n " " FRF_MENU_VERSION }
static const volatile struct game_block game_file[GAME_BLOCKS] __attribute__((section(".data.frfset"), aligned(512), used)) =
    { GB(0), GB(1), GB(2), GB(3), GB(4), GB(5), GB(6), GB(7) };
static struct game_block game_tab[GAME_BLOCKS] __attribute__((aligned(512)));
extern uint8_t __bootstrap_start[];
extern volatile struct frf_um_shared *frf_um_host;

static struct set_data set_now;                  /* what was read at power-on */
static int set_have;
static volatile int set_empty;                   /* the last one was "forget them" */
static uint64_t set_when;

static uint32_t set_sum(const void *d, unsigned n)
{
    const uint8_t *p = (const uint8_t *)d; uint32_t s = 2166136261u;
    for (unsigned i = 0; i < n; i++) s = (s ^ p[i]) * 16777619u;
    return s;
}
static uint32_t hdf_ro[8];
int frf_hdf_kept_ro(const char *name)
{
    const uint32_t s = set_sum(name, (unsigned)osd_len(name));
    for (int i = 0; i < 8; i++) if (hdf_ro[i] == s) return 1;
    return 0;
}
/* as the menu has them now: a file that is not there keeps what was saved */
static void hdf_ro_now(void)
{
    for (int k = 0; k < FRF_FILES_HDFS; k++) {
        const struct frf_hdf *h = &frf_files.hdf[k];
        if (!h->on) continue;
        const uint32_t s = set_sum(h->name, (unsigned)osd_len(h->name)); int at = -1, room = -1;
        for (int i = 7; i >= 0; i--) { if (hdf_ro[i] == s) at = i; if (!hdf_ro[i]) room = i; }
        if (h->ro && at < 0) hdf_ro[room < 0 ? k : room] = s;
        if (!h->ro && at >= 0) hdf_ro[at] = 0;
    }
}
static int set_in(int v, int lo, int hi, int other) { return v >= lo && v <= hi ? v : other; }
/* start.c, when cmdline.txt has been read and before anything is built from these */
void frf_settings_early(int off)
{
    extern volatile int frf_usb_next;
    const volatile uint8_t *from = (const volatile uint8_t *)&set_file.d; uint8_t *to = (uint8_t *)&set_now;
    for (int k = 0; k < GAME_BLOCKS; k++) {
        const volatile uint8_t *g = (const volatile uint8_t *)&game_file[k];
        for (unsigned i = 0; i < 512; i++) ((uint8_t *)&game_tab[k])[i] = g[i];
        if (off || game_tab[k].len != sizeof game_tab[k].g || set_sum(game_tab[k].g, sizeof game_tab[k].g) != game_tab[k].sum)
            for (unsigned i = 64; i < 512; i++) ((uint8_t *)&game_tab[k])[i] = 0;
    }
    if (off || set_file.len != sizeof set_now) return;
    for (unsigned i = 0; i < sizeof set_now; i++) to[i] = from[i];
    if (set_now.layout != SET_LAYOUT || set_sum(&set_now, sizeof set_now) != set_file.sum) return;
    set_now.kick[27] = set_now.first[31] = 0;
    { const volatile struct set_more *m = &set_file.m; uint32_t r[8];
      for (int i = 0; i < 8; i++) r[i] = m->ro[i];
      if (m->id == SET_MORE && m->sum == set_sum(r, sizeof r)) for (int i = 0; i < 8; i++) hdf_ro[i] = r[i]; }
    set_have = 1;
    frf_machine_next.chipset = set_in(set_now.chipset, 0, 2, 0);
    frf_machine_next.video = set_in(set_now.video, 0, 2, 0);
    frf_machine_next.chip = set_in(set_now.chip, 0, 2, 2);
    frf_usb_next = set_now.neptune == 1;
    frf_ppc_next = set_now.ppc != 0;
    frf_gpio_joy_set(set_now.gpio_joy == 1);
    frf_cpu_interpreter = (uint8_t)set_in(set_now.interp, 0, 2, 0);
    frf_cpu_speed_ips = set_now.ips;
    frf_boot_set_first(set_now.first);
}
const char *frf_settings_kick(void) { return set_have ? set_now.kick : ""; }
const uint8_t *frf_settings_bt(void) { return set_have ? set_now.bt : 0; }
/* when the picture is up; and once more after a start-up script has set its own with agaboot, unless the menu was used */
static volatile int set_phase, set_touched;      /* 0 nothing yet, 1 in, 2 somebody changed it, 3 in again */
static uint64_t set_seen;
/* the picture as a list, in the order of struct set_data; the volume last */
static const uint8_t pic_item[PIC_N] = { OI_SCAN, OI_SHAPE, OI_MASK, OI_LOOK, OI_SIZE, OI_SCALE, OI_BRIGHT, OI_GAMMA, OI_FLICKER,
                                         OI_SOFT_H, OI_SOFT_V, OI_HDMI_VOLUME };
static void pic_get(int8_t *v) { for (int i = 0; i < PIC_N; i++) v[i] = (int8_t)osd_value(pic_item[i]); }
static int pic_is(const int8_t *v) { for (int i = 0; i < PIC_N; i++) if (v[i] != (int8_t)osd_value(pic_item[i])) return 0; return 1; }
static void pic_put(const int8_t *v)
{
    aga_video_scan_select(0);
    aga_video_scan_value(set_in(v[0], 0, 100, 0));
    aga_video_set_scan_shape(set_in(v[1], 0, 5, 0));
    aga_video_set_mask(set_in(v[2], 0, 4, 0));
    aga_video_set_look(set_in(v[3], 0, 2, 1));
    aga_video_set_zoom(set_in(v[4], 0, 4, 0));
    aga_video_set_scale(set_in(v[5], 0, 7, 0));
    aga_brightness(set_in(v[6], 0, 4, 0));
    aga_gamma(set_in(v[7], 0, 2, 0));
    aga_flickerfix(v[8] == 1);
    aga_video_set_soft(0, set_in(v[9], 0, 100, 0));
    aga_video_set_soft(1, set_in(v[10], 0, 100, 0));
    aga_hdmi_volume(set_in(v[11], -1, 4, 0));
}
static volatile uint32_t game_now;               /* the game that runs, 0: none */
static volatile int pic_own;                     /* the picture on screen is this game's own */
static int8_t pic_before[PIC_N];                 /* what was there when it started */
/* What the menu has set, or the card keeps, goes before what a start-up script sets with agaboot: after power-on, and after
 * every reset too. Nobody has used the menu and nothing is saved: the script has its way. */
static int8_t set_want[PIC_N];
static volatile int set_again;
static int set_used;
void frf_picture_keep(void) { __atomic_store_n(&set_again, 1, __ATOMIC_RELEASE); }       /* core 0: the Amiga is being reset */
static void set_picture(void)
{
    const struct set_data *d = &set_now;
    uint64_t f, now;
    if (set_touched) set_used = 1;
    if (__atomic_exchange_n(&set_again, 0, __ATOMIC_ACQ_REL) && set_phase && (set_have || set_used)) {
        if (pic_own) for (int i = 0; i < PIC_N; i++) set_want[i] = pic_before[i];       /* a game's own is not everybody's */
        else if (set_phase != 2) pic_get(set_want);
        set_phase = 1; set_touched = 0; set_seen = mbox_now();
    }
    if (set_phase == 3 || (!set_have && !set_used) || pic_own) return;
    now = mbox_now();
    __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
    if (set_phase == 1) {
        if (set_touched || now - set_seen > 180 * f) { set_phase = 3; return; }
        if (!pic_is(set_want)) { set_phase = 2; set_seen = now; }
        return;
    }
    if (set_phase == 2 && now - set_seen < 2 * f) return;
    if (set_phase) { set_phase = 3; if (!set_touched) pic_put(set_want); return; }
    if (!set_have) { set_phase = 3; return; }
    set_phase = 1;
    set_seen = now;
    const int8_t v[PIC_N] = { d->scan, d->shape, d->mask, d->look, d->size, d->scale, d->bright, d->gamma, d->flicker,
                              d->soft_h, d->soft_v, d->volume };
    pic_put(v);
    pic_get(set_want);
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
/* Blocks on their way to the card, one at a time: 0 the settings, 1.. the games'. While a game runs they wait: the task that
 * writes them is AmigaOS's. Core 3 passes them on (set_pump). */
static struct set_block set_out;
static uint32_t set_dirty, set_lock, set_turn;
static int set_cur = -1;                         /* core 3: the one the task has */
static volatile uint32_t set_result, game_result; /* of the settings, of a game's picture; 0 not yet */
static void set_hold(void) { while (__atomic_exchange_n(&set_lock, 1u, __ATOMIC_ACQUIRE)) __asm__ volatile("yield"); }
static void set_free(void) { __atomic_store_n(&set_lock, 0u, __ATOMIC_RELEASE); }
static const char *set_why(uint32_t r)
{
    switch (r) {
    case FRF_SAVE_LOCKED:  return hvs_gen == 4 ? "Not saved: config.txt needs sdhc,unit0=rw" : "Not saved: config.txt needs emmc,unit0=rw";
    case FRF_SAVE_NO_FILE: return "Not saved: this kernel is not on the card.";
    case FRF_SAVE_NO_CARD: return "Not saved: no way to the SD card.";
    }
    return "Not saved: the SD card gave an error.";
}
static void set_pump(void)
{
    struct frf_um_save *w;
    const uint8_t *from; const volatile uint8_t *to;
    int k;
    if (set_cur < 0 && !__atomic_load_n(&set_dirty, __ATOMIC_ACQUIRE)) return;
    w = set_board();
    if (set_cur >= 0) {
        if (!w || w->magic != FRF_UM_SAVE_MAGIC || w->ask != set_turn) __atomic_fetch_or(&set_dirty, 1u << set_cur, __ATOMIC_ACQ_REL);
        else if (w->done != w->ask) return;
        else if (!(__atomic_load_n(&set_dirty, __ATOMIC_ACQUIRE) & 1u << set_cur)) {
            if (set_cur) game_result = w->result; else set_result = w->result;
            kprintf("[SETTINGS] block %d: %s\n", set_cur, w->result == FRF_SAVE_OK ? "on the card" : set_why(w->result));
        }
        set_cur = -1;
    }
    if (!w || !(k = (int)__atomic_load_n(&set_dirty, __ATOMIC_ACQUIRE))) return;
    k = __builtin_ctz((unsigned)k);
    from = k ? (const uint8_t *)&game_tab[k - 1] : (const uint8_t *)&set_out;
    to = k ? (const volatile uint8_t *)&game_file[k - 1] : (const volatile uint8_t *)&set_file;
    if (__atomic_exchange_n(&set_lock, 1u, __ATOMIC_ACQUIRE)) return;       /* being filled in: next time */
    __atomic_fetch_and(&set_dirty, ~(1u << k), __ATOMIC_ACQ_REL);
    w->magic = 0;
    __asm__ volatile("dmb ish" ::: "memory");
    for (int i = 0; i < 512; i++) w->block[i] = from[i];
    set_free();
    w->offset = (uint32_t)((uintptr_t)to - (uintptr_t)__bootstrap_start);
    w->done = set_turn; w->result = 0;
    if (!++set_turn) set_turn = 1;
    w->ask = set_turn;
    __asm__ volatile("dmb ish" ::: "memory");
    w->magic = FRF_UM_SAVE_MAGIC;
    __asm__ volatile("dsb ish" ::: "memory");
    set_cur = k;
}
static void set_save(int empty)
{
    struct set_block *const p = &set_out;
#define b (*p)
    struct set_data *d = &b.d;
    const char *s;
    int i;
    set_shown = 1; set_empty = empty;
    set_when = mbox_now();
    set_hold();
    for (i = 0; i < (int)sizeof b; i++) ((uint8_t *)&b)[i] = 0;
    for (i = 0; i < 64; i++) b.id[i] = set_file.id[i];
    if (!empty) {
        d->layout = SET_LAYOUT; d->ips = frf_cpu_speed_ips;
        if (frf_kicks) for (s = frf_kick[frf_kick_next].name, i = 0; i < 27 && s[i]; i++) d->kick[i] = s[i];
        else for (i = 0; i < 27; i++) d->kick[i] = set_now.kick[i];
        for (s = frf_boot_first(), i = 0; i < 31 && s[i]; i++) d->first[i] = s[i];
        d->chipset = (int8_t)frf_machine_next.chipset; d->video = (int8_t)frf_machine_next.video; d->chip = (int8_t)frf_machine_next.chip;
        d->neptune = (int8_t)!!frf_usb_next; d->ppc = (int8_t)!!frf_ppc_next;
        int8_t v[PIC_N];                         /* a game's own picture is not everybody's */
        if (pic_own) for (i = 0; i < PIC_N; i++) v[i] = pic_before[i]; else pic_get(v);
        d->scan = v[0]; d->shape = v[1]; d->mask = v[2]; d->look = v[3]; d->size = v[4]; d->scale = v[5];
        d->bright = v[6]; d->gamma = v[7]; d->flicker = v[8]; d->soft_h = v[9]; d->soft_v = v[10]; d->volume = v[11];
        d->rgblock = (int8_t)rgb_lock; d->hud = (int8_t)hud_on;
        d->openwith = (int8_t)osd_mode; d->interp = (int8_t)frf_cpu_interpreter;
        d->gw_unit = (int8_t)gw_unit;
        d->gpio_joy = (int8_t)frf_gpio_joy_on();
        frf_bt_keep(d->bt, sizeof d->bt);
        b.len = sizeof *d; b.sum = set_sum(d, sizeof *d);
        hdf_ro_now();
        for (i = 0; i < 8; i++) b.m.ro[i] = hdf_ro[i];
        b.m.id = SET_MORE; b.m.sum = set_sum(b.m.ro, sizeof b.m.ro);
    }
#undef b
    set_result = 0;
    set_free();
    __atomic_fetch_or(&set_dirty, 1u, __ATOMIC_ACQ_REL);
}
/* ---- the game's own picture ---- */
extern void frf_game_look(void);                 /* aga_glue.c */
extern uint32_t frf_game_reply(void);
extern int frf_game_os(void);
static struct game_pic *game_find(uint32_t ident)
{
    if (ident) for (int k = 0; k < GAME_BLOCKS; k++) for (int i = 0; i < GAME_EACH; i++) if (game_tab[k].g[i].ident == ident) return &game_tab[k].g[i];
    return 0;
}
static void game_over(void)
{
    if (pic_own) pic_put(pic_before);
    pic_own = 0; game_now = 0; osd_dirty = 1;
}
/* core 3: has a WHDLoad game started or ended? */
static void game_watch(void)
{
    static uint64_t next, back;
    static int tries, asked;
    uint64_t now = mbox_now(), f;
    if (now < next) return;
    __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
    next = now + f / 4;
    int os = frf_game_os();
    if (asked) {
        uint32_t r = frf_game_reply();
        if (!r) { if (++asked > 40) asked = 0; return; }
        asked = 0;
        if (r > 2u && r != game_now) {
            game_over();                         /* one game straight after another */
            pic_get(pic_before);
            game_now = r; back = 0;
            const struct game_pic *g = game_find(r);
            if (g) { pic_put(g->v); pic_own = 1; }
        }
        next = now + (tries < 4 ? 1u : 3u) * f;
        return;
    }
    if (os == 1) {                               /* a game goes back to AmigaOS to load from disk, too: only when it lasts */
        tries = 0;
        if (!game_now) return;
        if (!back) back = now;
        else if (now - back > 3 * f) { back = 0; game_over(); }
        return;
    }
    back = 0;
    if (game_now || tries >= (os < 0 ? 60 : 8)) return;
    tries++; asked = 1;
    frf_game_look();
}
static void game_save(void)
{
    struct game_pic *g = game_find(game_now), *t;
    uint32_t last = 0;
    int k, i;
    if (!game_now) return;
    set_hold();
    if (g && pic_is(g->v)) { g->ident = 0; k = (int)((struct game_block *)((uintptr_t)g & ~511ull) - game_tab); pic_own = 0; }
    else {
        for (k = 0; k < GAME_BLOCKS; k++) for (i = 0; i < GAME_EACH; i++) if (game_tab[k].g[i].stamp > last) last = game_tab[k].g[i].stamp;
        for (k = 0; !g && k < GAME_BLOCKS; k++) for (i = 0; !g && i < GAME_EACH; i++) if (!game_tab[k].g[i].ident) g = &game_tab[k].g[i];
        if (!g) for (g = &game_tab[0].g[0], k = 0; k < GAME_BLOCKS; k++) for (i = 0; i < GAME_EACH; i++) { t = &game_tab[k].g[i]; if (t->stamp < g->stamp) g = t; }
        g->ident = game_now; g->stamp = last + 1; pic_get(g->v);
        k = (int)((struct game_block *)((uintptr_t)g & ~511ull) - game_tab);
        pic_own = 1;
    }
    game_tab[k].len = sizeof game_tab[k].g; game_tab[k].sum = set_sum(game_tab[k].g, sizeof game_tab[k].g);
    set_free();
    game_result = 0;
    __atomic_fetch_or(&set_dirty, 2u << k, __ATOMIC_ACQ_REL);
    osd_dirty = 1;
}
static const char *game_text(void)
{
    const struct game_pic *g = game_find(game_now);
    return !game_now ? "No game running" : !g ? "Not saved" : pic_is(g->v) ? "Saved" : "Changed";
}
static const char *game_note(void)
{
    const struct game_pic *g = game_find(game_now);
    if (game_result > FRF_SAVE_OK) return set_why(game_result);
    return !game_now ? "Start a WHDLoad game, then open this menu in it." : !g ? "Enter: this game always starts with this picture."
         : !pic_is(g->v) ? "Enter: keep the changes for this game." : game_result || !(set_dirty >> 1 || set_cur > 0) ? "Kept for this game. Enter: forget it." : "On the card when the game ends. Enter: forget it.";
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
/* ---- a newer version: asked here, done by AmigaOS, which has the network (amiga/usbmass/update.c) ---- */
#ifdef FRF_PI4_XHCI_HID
#define UP_REPO "futureretrofusion/EMU68AGA-Pi4-Bare-Metal"
#define UP_MARK "-Pi4-RC"
#define UP_BOARD "pi4"
#else
#define UP_REPO "futureretrofusion/EMU68AGA-Bare-Metal"
#define UP_MARK "-Pi3-RC"
#define UP_BOARD "pi3"
#endif
static struct frf_um_update *update_board(void)
{
    volatile struct frf_um_shared *s = __atomic_load_n(&frf_um_host, __ATOMIC_ACQUIRE);
    return s ? (struct frf_um_update *)((uintptr_t)s + FRF_UM_UPDATE_OFFSET) : 0;
}
static uint32_t update_turn;
static int update_busy(const struct frf_um_update *w) { return w->magic == FRF_UM_UPDATE_MAGIC && w->ask == update_turn && w->done != w->ask; }
static void update_ask(uint32_t what)
{
    struct frf_um_update *w = update_board();
    const char *v = FRF_MENU_VERSION;
    uint32_t rc = 0;
    if (!w || update_busy(w)) return;
    for (const char *p = v; *p; p++) if (p[0] == 'R' && p[1] == 'C') for (p += 2; *p >= '0' && *p <= '9'; p++) rc = rc * 10 + (uint32_t)(*p - '0');
    w->magic = 0;
    __asm__ volatile("dmb ish" ::: "memory");
    osd_cat(w->repo, UP_REPO); osd_cat(w->mark, UP_MARK); osd_cat(w->board, UP_BOARD);
    for (unsigned i = 0; i < sizeof w->running; i++) { w->running[i] = i + 1 < sizeof w->running ? *v : 0; if (*v) v++; }
    w->rc = rc; w->what = what; w->error = w->detail = w->percent = 0; w->state = FRF_UP_NONE;
    w->done = update_turn;
    if (!++update_turn) update_turn = 1;
    w->ask = update_turn;
    __asm__ volatile("dmb ish" ::: "memory");
    w->magic = FRF_UM_UPDATE_MAGIC;
    __asm__ volatile("dsb ish" ::: "memory");
}
static uint32_t update_state(void)
{
    const struct frf_um_update *w = update_board();
    return w && w->magic == FRF_UM_UPDATE_MAGIC && w->ask == update_turn ? w->state : FRF_UP_NONE;
}
static void update_open(void)                   /* what was installed already is only told again */
{
    if (update_state() != FRF_UP_READY) update_ask(1);
}
static int update_go(void)
{
    const struct frf_um_update *w = update_board();
    if (!w || update_busy(w)) return 0;
    switch (update_state()) {
    case FRF_UP_READY: return 1;
    case FRF_UP_NEWER: update_ask(2); return 0;
    default: update_ask(1); return 0;
    }
}
static const char *update_button(void)
{
    const struct frf_um_update *w = update_board();
    if (!w || update_busy(w)) return 0;
    switch (update_state()) {
    case FRF_UP_READY: return "Restart the Pi";
    case FRF_UP_NEWER: return "Download and install";
    default: return "Look again";
    }
}
static const char *update_row(void)
{
    switch (update_state()) {
    case FRF_UP_LOADING: case FRF_UP_WRITING: return "Being installed...";
    case FRF_UP_READY: return "Ready: restart";
    case FRF_UP_NEWER: return "There is one";
    default: return "Look on GitHub";
    }
}
static void update_text(int row, char *buf, int max)
{
    static const char *const why[][2] = {
        [FRF_UPE_NONE] = { "", "" },
        [FRF_UPE_START] = { "AmigaOS is not ready for it.", "Start the Workbench and its network, then look again." },
        [FRF_UPE_NET] = { "No network connection.", "Connect the Amiga to the internet first, then look again." },
        [FRF_UPE_SSL] = { "AmiSSL 5 is missing, or too old.", "It makes the secure connection to GitHub: install it from aminet.net." },
        [FRF_UPE_CLOCK] = { "The Amiga's date is wrong.", "Secure connections need it: set it in Prefs/Time, then look again." },
        [FRF_UPE_HOST] = { "GitHub was not found.", "The network runs, but not its name server (DNS)." },
        [FRF_UPE_CERT] = { "GitHub's certificate could not be checked.", "AmiSSL's certificates may be old. Nothing was fetched." },
        [FRF_UPE_HTTP] = { "GitHub did not send it.", "Try again later." },
        [FRF_UPE_ANSWER] = { "GitHub's answer could not be read.", "Try again later." },
        [FRF_UPE_MEMORY] = { "Not enough free memory.", "Close some programs, then look again." },
        [FRF_UPE_SUM] = { "What arrived was damaged.", "It was thrown away; nothing was changed. Try again." },
        [FRF_UPE_CARD] = { "The card's start partition could not be opened.", "Nothing was changed." },
        [FRF_UPE_CONFIG] = { "config.txt is set up in a way this does not know.", "Nothing was changed. Please update it on a PC." },
        [FRF_UPE_KERNEL] = { "config.txt names another kernel than the running one.", "Nothing was changed. Please update it on a PC." },
        [FRF_UPE_ROOM] = { "The card's start partition is full.", "Nothing was changed. Delete an old kernel there, then try again." },
        [FRF_UPE_WRITE] = { "The card could not be written.", "The old version is still the one that starts." } };
    const struct frf_um_update *w = update_board();
    uint32_t st = update_state(), e; char *p = buf;
    (void)max; *p = 0;
    if (!w) { if (!row) osd_cat(p, "Not ready yet."); return; }
    if (row == 1) { p = osd_cat(p, "Running now: "); osd_cat(p, FRF_MENU_VERSION); return; }
    switch (st) {
    case FRF_UP_NONE:
        osd_cat(p, row == 0 ? "Asking AmigaOS..." : row == 3 ? "It needs the Workbench running, and its network." : row == 4 ? "It does not answer while a game has the machine." : ""); return;
    case FRF_UP_LOOKING: if (!row) osd_cat(p, "Looking on GitHub..."); return;
    case FRF_UP_LATEST: if (!row) osd_cat(p, "You have the newest version."); return;
    case FRF_UP_NEWER:
        if (!row) { p = osd_cat(p, "There is a newer version: "); for (int i = 0; i < 39 && w->tag[i]; i++) *p++ = w->tag[i]; *p = 0; }
        else if (row - 2 < FRF_UP_LINES) { const char *q = (const char *)w->news[row - 2]; for (int i = 0; i < FRF_UP_WIDTH && q[i]; i++) *p++ = q[i]; *p = 0; }
        return;
    case FRF_UP_LOADING: case FRF_UP_WRITING:
        if (!row) { p = osd_cat(p, st == FRF_UP_LOADING ? "Downloading... " : "Writing it to the card... "); p = osd_num(p, (int)w->percent); osd_cat(p, " %"); }
        else if (row == 3) osd_cat(p, "Do not switch off. The old version stays on the card.");
        return;
    case FRF_UP_READY:
        if (!row) osd_cat(p, "Installed. It starts when the Pi does the next time.");
        else if (row == 3) { p = osd_cat(p, "On the card as "); for (int i = 0; i < 39 && w->file[i]; i++) *p++ = w->file[i]; *p = 0; }
        else if (row == 4) osd_cat(p, "The old version is still there, named in config.txt above the new one.");
        else if (row == 5) osd_cat(p, "Save your work before you restart.");
        return;
    default:
        e = w->error < sizeof why / sizeof *why ? w->error : FRF_UPE_ANSWER;
        if (!row) osd_cat(p, why[e][0]);
        else if (row == 3) osd_cat(p, why[e][1]);
        else if (row == 5 && w->detail) { p = osd_cat(p, "("); p = osd_num(p, (int)w->detail); osd_cat(p, ")"); }
    }
}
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
    if (!w) return "Not saved yet: waits for AmigaOS.";
    if (!set_result) {
        __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
        return mbox_now() - set_when < 4 * f ? "Saving to the SD card..." : "Waits for AmigaOS: saved when the game ends.";
    }
    if (set_result != FRF_SAVE_OK) return set_why(set_result);
    return set_empty ? "Standard settings from the next power-on." : "Saved. Kept when the power is off.";
}
