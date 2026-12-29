/* The settings menu on screen: a layer of its own in the display hardware, over
 * an Amiga picture and over Picasso96's.
 * SPDX-License-Identifier: GPL-2.0-only
 * Included by aga_hvs.c, and by tests/test_menu_plane.c with a made-up HVS. */
#ifndef FRF_MENU_PLANE_H
#define FRF_MENU_PLANE_H
/* ---- the layer ---------------------------------------------------------------
   Two 32-bit pictures; the HVS shows one ("front"). For each there is a note of
   what it holds, in pens (layer_has). A new drawing is compared with the front's
   note: the same, and nothing happens. Else the rows in which the BACK one is out
   of date are written, only those are cleaned out of the cache, and the two change
   places. Drawing happens when something was pressed, and five times a second for
   the numbers that change by themselves. The memory is mmu.c's, outside the
   guest's. */
#ifndef FRF_KERNEL_MAP
#define FRF_DSB() __asm__ volatile("dsb sy" ::: "memory")
#define FRF_KERNEL_MAP 0xffffff9000000000ull   /* the kernel's cached 1:1 map of RAM */
#endif
extern uintptr_t frf_menu_phys;
extern uint32_t frf_menu_bytes;
extern void arm_flush_cache(uintptr_t addr, uint32_t length);

static uint8_t layer_ink[MW * MH] __attribute__((aligned(8)));
static uint8_t layer_has[2][MW * MH] __attribute__((aligned(8)));
static struct { uint32_t w, h, sx, sy, pitch; } layer_fmt[2];   /* what each picture was written as; w 0: nothing */
static int layer_front, layer_wait;
static volatile int osd_dirty;                 /* something was pressed: draw at the next frame */
static uint32_t osd_pl_x, osd_pl_y, osd_pl_w, osd_pl_h;
static volatile int osd_pl_sx = 1, osd_pl_sy = 2;
static volatile int osd_win_dx, osd_win_dy;    /* moved by the title bar, display pixels off the middle */

/* The pointer: a second, small layer, so moving it draws nothing. It lies behind
   the two pictures (mmu.c leaves it the room). */
#define OSD_PTR_BYTES 65536u
static volatile int osd_mx = -1, osd_my;       /* its tip, display pixels; -1: the middle */
static uint32_t ptr_scale;

static uintptr_t layer_phys(int b) { return frf_menu_phys + (uintptr_t)b * (frf_menu_bytes / 2u); }
static uint32_t ptr_pitch(void) { return (PTR_W * ptr_scale + 3u) & ~3u; }
static void ptr_draw(uint32_t scale)
{
    if (ptr_scale == scale) return;
    ptr_scale = scale;
    uint32_t *d = (uint32_t *)(FRF_KERNEL_MAP + frf_menu_phys + frf_menu_bytes), pitch = ptr_pitch();
    for (uint32_t y = 0; y < PTR_N * scale; y++)
        for (uint32_t x = 0; x < pitch; x++)
            *d++ = x < PTR_W * scale ? osd_ptr_pixel((int)(x / scale), (int)(y / scale)) : 0;
    arm_flush_cache(FRF_KERNEL_MAP + frf_menu_phys + frf_menu_bytes, pitch * PTR_N * scale * 4u);
}

/* The window's size on this display: hires pixels, so twice as high as wide, as
   large as fits with a little air. 1:1 where even that does not fit; 0 none. */
static uint32_t layer_scale(uint32_t w, uint32_t h)
{
    if (w > disp_w || h > disp_h) return 0;
    uint32_t best = 0;
    for (uint32_t k = 1; k <= 4; k++) {
        uint32_t dw = MW * k, dh = 2u * MH * k;
        if (dw * 100u > disp_w * 97u || dh * 100u > disp_h * 97u || ((dw + 3u) & ~3u) * dh * 4u > frf_menu_bytes / 2u) break;
        best = k;
    }
    return best ? best : ~0u;
}

static void menu_layer_update(int rtg)
{
    int menu = osd_open, line = !menu && rtg && (hud_on || frf_paused);      /* over an Amiga picture the line is in the frame (osd_render) */
    if (menu || line) hud_sample();
    if (!frf_menu_phys || !disp_w || !(menu || line)) { menu_layer_on = 0; return; }

    struct canvas c = { layer_ink, MW, MH };
    if (line) { c.w = HUD_W; c.h = HUD_H; }
    uint32_t k = layer_scale((uint32_t)c.w, (uint32_t)c.h), sx = k == ~0u ? 1 : k, sy = k == ~0u ? 1 : 2 * k;
    if (!k) { menu_layer_on = 0; return; }
    uint32_t w = (uint32_t)c.w * sx, h = (uint32_t)c.h * sy, pitch = (w + 3u) & ~3u;
    int shown = menu_layer_on && layer_fmt[layer_front].w == w && layer_fmt[layer_front].h == h && layer_fmt[layer_front].sx == sx;

    /* where: by itself, no drawing needed for a move */
    int mx = (int)(disp_w - w), my = (int)(disp_h - h);
    int x = menu ? mx / 2 + osd_win_dx : mx - 16, y = menu ? my / 2 + osd_win_dy : 16;
    osd_pl_x = (uint32_t)(x < 0 ? 0 : x > mx ? mx : x);
    osd_pl_y = (uint32_t)(y < 0 ? 0 : y > my ? my : y);
    osd_pl_w = w; osd_pl_h = h; osd_pl_sx = (int)sx; osd_pl_sy = (int)sy;
    if (menu) ptr_draw(2 * sx);

    if (shown && !__atomic_exchange_n(&osd_dirty, 0, __ATOMIC_ACQ_REL) && layer_wait-- > 0) return;
    layer_wait = 10;
    if (menu) osd_draw(&c); else hud_draw(&c);

    int b = shown ? 1 - layer_front : layer_front, changed = !shown;
    if (shown) for (int r = 0; r < c.h && !changed; r++) changed = !cv_row_same(layer_ink + r * c.w, layer_has[layer_front] + r * c.w, c.w);
    if (!changed) return;
    int fits = layer_fmt[b].w == w && layer_fmt[b].h == h && layer_fmt[b].sx == sx;
    uint32_t *d = (uint32_t *)(FRF_KERNEL_MAP + layer_phys(b));
    for (int r = 0; r < c.h; r++) {
        uint8_t *now = layer_ink + r * c.w, *was = layer_has[b] + r * c.w;
        if (fits && cv_row_same(now, was, c.w)) continue;
        uint32_t *line0 = d + (uint32_t)r * sy * pitch;
        cv_expand(now, c.w, line0, (int)pitch, (int)sx, (int)sy);
        arm_flush_cache((uintptr_t)line0, pitch * sy * 4u);
        for (int i = 0; i < c.w; i++) was[i] = now[i];
    }
    FRF_DSB();
    layer_fmt[b].w = w; layer_fmt[b].h = h; layer_fmt[b].sx = sx; layer_fmt[b].sy = sy; layer_fmt[b].pitch = pitch;
    layer_front = b;
    menu_layer_on = 1;
}

/* ---- as display-list words ----------------------------------------------------
   Pixel for pixel, so neither scaler nor line memory. How a layer covers what is
   under it: */
enum { LAY_PIXELS, LAY_GLASS, LAY_SOLID };     /* each pixel's own alpha; the whole half see-through; opaque */
#define OSD_PLANE_WORDS 16u                    /* both layers, on either HVS */
static uint32_t layer_words(uint32_t at, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uintptr_t phys, uint32_t pitch, int cover)
{
    uint32_t word[8], n = 1;
    if (hvs_gen == 4) {
        word[n++] = (cover == LAY_GLASS ? 0xA0000000u : 0xFF000000u) | y << 12 | x;
        word[n++] = (uint32_t)cover << 30 | h << 16 | w;
        word[0] = CTL_PIXEL_ORDER(ORDER_VC4_ARGB_BYTES) | VC4_CTL_UNITY;
    } else {
        word[n++] = POS0_X(x) | POS0_Y(y);
        word[n++] = cover == LAY_GLASS ? 1u << 30 | POS2_ALPHA(0xA00) : POS2_ALPHA(0xFFF);
        word[n++] = POS2_H(h) | POS2_W(w);
        word[0] = CTL_PIXEL_ORDER(ORDER_BGRA) | 1u << 15;
    }
    word[n++] = 0;                             /* the HVS's own */
    word[n++] = 0xC0000000u | (uint32_t)phys;
    word[n++] = 0;                             /* the HVS's own */
    word[n++] = pitch * 4u;
    word[0] |= CTL_VALID | CTL_WORDS(n) | CTL_ALPHA_EXPAND | CTL_RGB_EXPAND | CTL_FORMAT(FMT_RGBA8888);
    for (uint32_t i = n; i-- > 0; ) dl_wr(at + i, word[i]);
    return at + n;
}
static uint32_t menu_layer(uint32_t at)
{
    at = layer_words(at, osd_pl_x, osd_pl_y, osd_pl_w, osd_pl_h, layer_phys(layer_front), layer_fmt[layer_front].pitch,
                     osd_open && osd_glass ? LAY_GLASS : LAY_SOLID);
    int x = osd_mx < 0 ? (int)disp_w / 2 : osd_mx, y = osd_mx < 0 ? (int)disp_h / 2 : osd_my;
    if (!osd_open || !ptr_scale || x >= (int)disp_w || y >= (int)disp_h) return at;
    uint32_t w = PTR_W * ptr_scale, h = PTR_N * ptr_scale, rw = disp_w - (uint32_t)x, rh = disp_h - (uint32_t)y;
    return layer_words(at, (uint32_t)x, (uint32_t)y, w < rw ? w : rw, h < rh ? h : rh,
                       frf_menu_phys + frf_menu_bytes, ptr_pitch(), LAY_PIXELS);
}

/* ---- the menu over Picasso96's screen (after Pi 4 R164 / R165) -------------
   VideoCore.card keeps its display list and its picture. While the menu is up
   the HVS walks a copy of that list with the menu's plane at its end, in
   display-list memory the survey found empty - none found, no menu. The copy
   is made again every frame: the card moves the mouse pointer by writing into
   its own list. When the card switches lists itself, the next frame's copy is
   of the new one. */
static uint32_t rtgm_base, rtgm_cur;           /* the card's list; mine on screen, 0 none */
static int rtgm_pending;                       /* handed back, not latched yet */

/* the list the card means to be on screen */
static uint32_t rtg_live(void)
{
    uint32_t live = reg_rd(REG_DISPLIST1);
    return rtgm_cur && (live == LIST_A || live == LIST_B) ? rtgm_base : live;
}
static int rtgm_settle(void)
{
    uint32_t active = reg_rd(REG_DISPLACT1);
    if (active == LIST_A || active == LIST_B) return 0;
    dl_return();
    rtgm_pending = 0;
    return 1;
}
/* 1: Picasso96 has the display again and my words are given back */
static int rtgm_release(void)
{
    if (rtgm_cur) {
        uint32_t live = reg_rd(REG_DISPLIST1);
        if (live == LIST_A || live == LIST_B) reg_wr(REG_DISPLIST1, rtgm_base);
        rtgm_cur = 0;
        menu_layer_on = 0;
        rtgm_pending = 1;
        wait_latched(rtgm_base, 25000);
    }
    return !rtgm_pending || rtgm_settle();
}
/* one word of a list in use: read until two agree. HVS's own context words
   change under the read and do not matter, so no log line as dl_rd's. */
static uint32_t rtgm_word(uint32_t w)
{
    uint32_t v = dl_peek(w), x;
    for (int k = 0; k < 6 && (x = dl_peek(w)) != v; k++) v = x;
    return v;
}
/* a plane no bigger than a mouse pointer (the source size, unity or scaled) */
static int rtgm_small(uint32_t w, uint32_t ctl)
{
    uint32_t size = hvs_gen == 4 ? rtgm_word(w + (ctl & VC4_CTL_UNITY ? 2 : 3)) : rtgm_word(w + (ctl & (1UL << 15) ? 3 : 4));
    return (size & 0xfff) <= 64 && ((size >> 16) & 0xfff) <= 64;
}
static int rtg_list_ok(uint32_t l)
{
    if (!l || l >= DL_RAM_WORDS - 0x70u || (dl_borrowed && (l == LIST_A || l == LIST_B))) return 0;
    return list_len(l) > 0;
}
/* Room for my two lists. Words that read zero are best, but nothing clears
   this RAM at power-on and on a Pi 3 a long run of zeros need not exist. The
   card keeps its own below 0x500 (dl_survey), so then any place above that is
   clear of the list on screen; dl_borrow() keeps what was there. */
static int rtg_room(uint32_t base, uint32_t n)
{
    dl_survey();
    if (aga_dl_free_len >= DL_SPAN) return 1;
    for (uint32_t at = 0x600; at + DL_SPAN <= DL_RAM_WORDS; at += 0x100) {
        if (at < base + n + 0x20u && base < at + DL_SPAN) continue;
        LIST_A = at; LIST_B = at + LIST_STRIDE; KERNEL_WORD = LIST_B + LIST_STRIDE;
        return 1;
    }
    return 0;
}
/* It will not go over the card's picture: the window comes up on the Amiga's
   own picture instead (aga_video_present), and says why. */
static volatile int osd_over_aga;
static const char *osd_no_rtg;
static void rtg_refuse(const char *why)
{
    if (!osd_open) return;
    osd_no_rtg = why;
    osd_over_aga = 1;
}
/* core 3, once a frame while no Amiga picture is on HDMI */
static void rtg_idle(void)
{
    if (rtgm_pending && !rtgm_settle()) return;
    uint32_t base = rtg_live();
    int ok = !cur_list && rtg_list_ok(base);
    if (!ok) rtg_refuse(cur_list ? "RTG: HDMI was still the Amiga's" : base ? "RTG: its display list cannot be read" : "RTG: it has no display list");
    __atomic_store_n(&frf_osd_native_video_active, 2u, __ATOMIC_RELEASE);
    if (!ok || !(osd_open || hud_on || frf_paused)) { (void)rtgm_release(); return; }
    uint32_t active = reg_rd(REG_DISPLACT1), live = reg_rd(REG_DISPLIST1);
    if (rtgm_cur && (active == LIST_A || active == LIST_B)) osd_seen = 1;  /* the HVS did take one of mine */
    if (rtgm_cur && live == rtgm_cur && active != rtgm_cur) return;       /* the last one is not up yet */
    uint32_t n = list_len(base);
    if (!rtgm_cur) {
        if (!rtg_room(base, n)) {
            aga_diag_log("[RTG] menu: no free display-list memory");
            rtg_refuse("RTG: no room for a display list");
            hud_on = 0;
            return;
        }
        dl_borrow();
    }
    menu_layer_update(1);
    if (!menu_layer_on || n + OSD_PLANE_WORDS + 1u > LIST_STRIDE) {
        if (!rtgm_cur) dl_return();
        rtg_refuse(!frf_menu_phys ? "RTG: no memory for the window" : !menu_layer_on ? "RTG: the screen is too small" : "RTG: its display list is too long");
        (void)rtgm_release();
        return;
    }
    uint32_t block = active == LIST_A ? LIST_B : LIST_A, o = block;      /* never the one being walked */
    rtgm_base = base;
    for (uint32_t i = 0; i < n; ) {
        uint32_t ctl = rtgm_word(base + i), k = (ctl >> 24) & 0x3f;
        /* the card's mouse pointer stands still while the window has the
           mouse: only one pointer on screen */
        int skip = osd_open && i && rtgm_small(base + i, ctl);
        for (uint32_t j = 0; j < k && !skip; j++) dl_wr(o++, j ? rtgm_word(base + i + j) : ctl);
        i += k ? k : n;
    }
    o = menu_layer(o);
    dl_wr(o++, LIST_END);
    FRF_DSB();
    /* the card switched lists while this one was built: its switch stands,
       and the next frame's copy is of that list */
    if (rtg_live() != base) { if (!rtgm_cur) dl_return(); return; }
    reg_wr(REG_DISPLIST1, block);
    rtgm_cur = block;
}
/* Once a frame, first of all: a menu that is open must be on the screen. If it
   was not for 300 ms, whatever the reason, it goes to the Amiga's picture. */
static void osd_watch(void)
{
    static int unseen;
    if (!osd_open || osd_over_aga || osd_seen) unseen = 0;
    else if (++unseen > 15) {
        unseen = 0;
        rtg_refuse(rtgm_cur ? "RTG: the screen's driver took the display back" : "RTG: the menu never got its turn");
    }
    osd_seen = 0;
}
static const char *osd_no_rtg_note(void) { return osd_over_aga ? osd_no_rtg : 0; }
static int osd_rtg_screen(void)
{
    return __atomic_load_n(&frf_osd_native_video_active, __ATOMIC_ACQUIRE) == 2u;
}
#endif
