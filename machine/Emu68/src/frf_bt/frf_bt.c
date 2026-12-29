/* SPDX-License-Identifier: GPL-2.0-only
 * Bluetooth LE gamepads (Xbox pads and their like) on the Pi's own radio, on the ARM side: they play on the Workbench, in
 * games and in the menu, whoever has the USB controller.
 *
 * HCI, L2CAP, ATT, SMP and the HID report map are after AGA-STORM 1.125-1's Bluetooth process (tools/agaboot/bt.c,
 * GPL-2.0-only), which runs under AmigaOS. What waits there waits here on a stack of its own: every wait goes back to
 * CPU1's USB loop, which comes again with frf_bt_poll().
 *
 * The radio's ROM firmware does without a patch file for this. Pairings last until power-off. */
#undef _FORTIFY_SOURCE                  /* no __memcpy_chk here */
#include <stdint.h>
#include <string.h>
#include "support.h"
#include "devicetree.h"
#include "frf_bt.h"
#include "frf_btcrypto.h"

/* ---- where the UART and the pins are ---- */
#define GPIO 0xf2200000ull
#define UART 0xf2201000ull
enum { DR=0, FR=0x18, IBRD=0x24, FBRD=0x28, LCRH=0x2c, CR=0x30, IFLS=0x34, IMSC=0x38, ICR=0x44 };
static uint32_t rd(uintptr_t a) { uint32_t v = LE32(*(volatile uint32_t *)a); __asm__ volatile("dsb sy":::"memory"); return v; }
static void wr(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = LE32(v); __asm__ volatile("dsb sy":::"memory"); }
static uint32_t now(void)                       /* us */
{
    uint64_t t, f;
    __asm__ volatile("isb; mrs %0, cntvct_el0; mrs %1, cntfrq_el0":"=r"(t),"=r"(f));
    return (uint32_t)(t * 1000000ull / f);
}

/* ---- the second stack ---- */
static uint8_t co_stack[24576] __attribute__((aligned(16)));
static void *co_mine, *co_main;
void frf_bt_switch(void **save, void *load);
__asm__(".text\n.align 2\n.global frf_bt_switch\nfrf_bt_switch:\n"
        "  sub sp, sp, #176\n  stp x19, x20, [sp]\n  stp x21, x22, [sp, #16]\n  stp x23, x24, [sp, #32]\n"
        "  stp x25, x26, [sp, #48]\n  stp x27, x28, [sp, #64]\n  stp x29, x30, [sp, #80]\n"
        "  stp d8, d9, [sp, #96]\n  stp d10, d11, [sp, #112]\n  stp d12, d13, [sp, #128]\n  stp d14, d15, [sp, #144]\n"
        "  mov x9, sp\n  str x9, [x0]\n  mov sp, x1\n"
        "  ldp x19, x20, [sp]\n  ldp x21, x22, [sp, #16]\n  ldp x23, x24, [sp, #32]\n"
        "  ldp x25, x26, [sp, #48]\n  ldp x27, x28, [sp, #64]\n  ldp x29, x30, [sp, #80]\n"
        "  ldp d8, d9, [sp, #96]\n  ldp d10, d11, [sp, #112]\n  ldp d12, d13, [sp, #128]\n  ldp d14, d15, [sp, #144]\n"
        "  add sp, sp, #176\n  ret\n");
static void later(void) { frf_bt_switch(&co_mine, co_main); }

/* ---- what the menu reads ---- */
static char line[2][2][48];
static volatile uint8_t line_at[2];
static volatile uint8_t ask_pair, ask_stop, ask_forget, pairing;
const char *frf_bt_text(int row) { return line[row & 1][line_at[row & 1] & 1]; }
int frf_bt_pairing(void) { return pairing || ask_pair; }
void frf_bt_pair(void) { if (frf_bt_pairing()) ask_stop = 1; else { ask_stop = 0; ask_pair = 1; } }
void frf_bt_forget(void) { ask_forget = 1; }
static void show(int row, const char *a, const char *b, const char *c)
{
    char *o = line[row][!line_at[row]];
    unsigned n = 0;
    const char *s[3] = { a, b, c };
    for (int i = 0; i < 3; i++) for (const char *p = s[i]; p && *p && n < 47; p++) o[n++] = *p;
    o[n] = 0;
    __asm__ volatile("dmb ish":::"memory");
    line_at[row] = !line_at[row];
}
static const char *hex2(unsigned v)
{
    static char t[6];
    static const char d[] = "0123456789abcdef";
    t[0] = ' '; t[1] = '('; t[2] = d[v >> 4 & 15]; t[3] = d[v & 15]; t[4] = ')'; t[5] = 0;
    return t;
}

/* ---- PL011 ---- */
static uint8_t ring[2048];
static uint32_t ring_in, ring_out;
static void drain(void)                         /* the FIFO holds 16 bytes: 1.4 ms */
{
    while (!(rd(UART + FR) & 0x10) && ring_in - ring_out < sizeof ring) ring[ring_in++ % sizeof ring] = (uint8_t)rd(UART + DR);
}
static int put(uint8_t b)
{
    uint32_t t = now();
    while (rd(UART + FR) & 0x20) { if (now() - t > 200000u) return 0; later(); }
    wr(UART + DR, b);
    return 1;
}
static int get(uint32_t us, uint8_t *b)
{
    uint32_t t = now();
    while (ring_in == ring_out) { drain(); if (ring_in != ring_out) break; if (now() - t > us) return 0; later(); }
    *b = ring[ring_out++ % sizeof ring];
    return 1;
}
static uint32_t cell(const char *node, const char *name, unsigned i, uint32_t def, unsigned *n)
{
    of_node_t *o = dt_find_node(node);
    of_property_t *p = o ? dt_find_property(o, name) : 0;
    if (!p || !p->op_value || p->op_length < 4) { if (n) *n = 0; return def; }
    const unsigned k = p->op_length / 4;
    if (n) *n = k;
    return BE32(((const uint32_t *)p->op_value)[i < k ? i : k - 1]);
}
static void us(uint32_t n) { uint32_t t = now(); while (now() - t < n) ; }
static int pins_up(void)                        /* how many pins the radio has: 2, or 4 with RTS and CTS */
{
    static const char at[] = "/soc/gpio@7e200000/uart0_pins";
    static const uint32_t dpin[4] = { 30, 31, 32, 33 }, dpul[4] = { 2, 0, 0, 2 };
    const int is_2711 = dt_find_node("/scb") != 0;
    unsigned n, k;
    (void)cell(at, "brcm,pins", 0, 0, &n);
    k = n < 2 || n > 6 ? 4 : n;
    for (unsigned i = 0; i < k; i++) {
        const uint32_t pin = k == n ? cell(at, "brcm,pins", i, 0, 0) : dpin[i];
        const uint32_t f = k == n ? cell(at, "brcm,function", i, 7, 0) : 7, pul = k == n ? cell(at, "brcm,pull", i, 0, 0) : dpul[i];
        if (pin < 28 || pin > 45) continue;
        const uintptr_t r = GPIO + 4 * (pin / 10);
        const unsigned s = 3 * (pin % 10);
        wr(r, (rd(r) & ~(7u << s)) | (f & 7) << s);
        if (is_2711) {
            const uintptr_t q = GPIO + 0xe4 + 4 * (pin / 16);
            const unsigned z = 2 * (pin % 16);
            wr(q, (rd(q) & ~(3u << z)) | (pul == 2 ? 1u : pul == 1 ? 2u : 0u) << z);
        } else {
            wr(GPIO + 0x94, pul & 3); us(5);
            wr(GPIO + 0x98 + 4 * (pin / 32), 1u << (pin % 32)); us(5);
            wr(GPIO + 0x94, 0); wr(GPIO + 0x98 + 4 * (pin / 32), 0);
        }
    }
    return (int)k;
}
static void uart_up(int flow)
{
    wr(UART + CR, 0);
    uint32_t t = now();
    while ((rd(UART + FR) & 8) && now() - t < 100000u) ;
    wr(UART + LCRH, 0); wr(UART + IMSC, 0); wr(UART + ICR, 0x7ff);
    wr(UART + IBRD, 26); wr(UART + FBRD, 3);    /* 115200 at 48 MHz */
    wr(UART + LCRH, 0x70);
    wr(UART + CR, flow ? 0xc301u : 0x0301u);
}

/* ---- HCI ---- */
#define LINKS 2
#define FIELDS 40
enum { W_NONE, W_BTN, W_X, W_Y, W_HAT };
struct field { uint8_t id, what, idx, size; uint16_t bit; int32_t lmin, lmax; };
struct bond { uint8_t used, atype, a[6], ltk[16], rnd[8], irk[16], has_irk; uint16_t ediv; uint32_t wait; char name[24]; };
static struct bond bonds[LINKS];
static uint8_t my_irk[16], step;            /* step: how far a pairing got, for the menu */
static struct link {
    uint16_t h;                                 /* 0xffff: free */
    int bond;
    uint8_t pa[7];                              /* type and address it is connected under */
    int8_t enc; uint8_t enc_st, play, shown;
    uint8_t l2[700]; int l2len, l2need, l2cid;
    uint8_t att[300]; int att_len;
    uint8_t smp[72], smpq[3][72], smpqn[3]; int smp_len, nq;
    struct bond nb; uint8_t keys, has_id, id_type, id_addr[6];
    struct field f[FIELDS]; int nf;
    uint16_t rep_h[8]; uint8_t rep_id[8]; int nrep;
    uint16_t joy; uint32_t buttons, reports;
    uint8_t why;                                /* why it went */
} links[LINKS];
static uint8_t ev[260], myaddr[6];
static int ev_code, ev_len;
static uint8_t pc_valid, pc_status, scan_on;
static uint16_t pc_h;
static int want = -1;
/* pads that look for somebody to pair with */
static struct cand { uint8_t a[6], atype, pad; int8_t rssi; char name[24]; } cand[8];
static int ncand;
static uint8_t collect;
static void misc(void);
static void acl_in(const uint8_t *a, int n);

static int cmd(uint16_t op, const uint8_t *p, int n)
{
    if (!put(1) || !put(op & 0xff) || !put(op >> 8) || !put(n)) return 0;
    for (int i = 0; i < n; i++) if (!put(p[i])) return 0;
    return 1;
}
static int event(uint32_t t)
{
    static uint8_t acl[1100];
    uint8_t b, c, l;
    for (;;) {
        if (!get(t, &b)) return 0;
        if (b == 4) {
            if (!get(100000, &c) || !get(100000, &l)) return 0;
            for (int i = 0; i < l; i++) if (!get(100000, &ev[i])) return 0;
            ev_code = c; ev_len = l;
            return 1;
        }
        if (b == 2) {
            for (int i = 0; i < 4; i++) if (!get(100000, &acl[i])) return 0;
            const int n = acl[2] | acl[3] << 8;
            if (n > (int)sizeof acl - 4) return 0;
            for (int i = 0; i < n; i++) if (!get(100000, &acl[4 + i])) return 0;
            acl_in(acl, n);
        }
    }
}
static void pump(uint32_t t) { if (event(t)) misc(); }
#define WAIT(cond, t_us) do { uint32_t t_ = now(); while (!(cond) && now() - t_ < (t_us)) pump(20000); } while (0)
static int call(uint16_t op, const uint8_t *p, int n)
{
    if (!cmd(op, p, n)) return -1;
    uint32_t t = now();
    while (now() - t < 2000000u) {
        if (!event(200000)) continue;
        if (ev_code == 0x0e && ev_len >= 4 && (ev[1] | ev[2] << 8) == op) return ev[3];
        if (ev_code == 0x0f && ev_len >= 4 && (ev[2] | ev[3] << 8) == op) return ev[0];
        misc();
    }
    return -1;
}
/* the saved settings: my own key, then the pads */
void frf_bt_keep(uint8_t *to, unsigned room)
{
    _Static_assert(sizeof my_irk + sizeof bonds <= 192, "frf_settings.h: set_data.bt");
    if (room < sizeof my_irk + sizeof bonds) return;
    memcpy(to, my_irk, sizeof my_irk);
    memcpy(to + sizeof my_irk, bonds, sizeof bonds);
}
static void restore(void)
{
    extern const uint8_t *frf_settings_bt(void);
    const uint8_t *from = frf_settings_bt();
    if (!from) return;
    memcpy(bonds, from + sizeof my_irk, sizeof bonds);
    int any = 0;
    for (int i = 0; i < LINKS; i++) { if (bonds[i].used != 1) bonds[i].used = 0; any |= bonds[i].used; bonds[i].wait = 0; bonds[i].name[sizeof bonds[i].name - 1] = 0; }
    if (any) memcpy(my_irk, from, sizeof my_irk);
}
static struct link *by_h(unsigned h) { for (int i = 0; i < LINKS; i++) if (links[i].h == h) return &links[i]; return 0; }
static void send(struct link *L, unsigned cid, const uint8_t *d, int n)
{
    const uint8_t h[9] = { 2, L->h & 0xff, L->h >> 8 & 0x0f, (n + 4) & 0xff, (n + 4) >> 8, n & 0xff, n >> 8, cid & 0xff, cid >> 8 };
    for (int i = 0; i < 9; i++) put(h[i]);
    for (int i = 0; i < n; i++) put(d[i]);
}

/* ---- the pad in the Amiga's port ---- */
extern void aga_virtual_joy_set(int port, uint16_t joydat, int fire), aga_virtual_pad_buttons(int port, uint32_t buttons);
extern int frf_pad_order_port(uint16_t key), frf_pad_order_claim(uint16_t key);
extern void frf_pad_order_release(uint16_t key);
#define KEY(L) ((uint16_t)(0xb700u + ((L) - links)))
static void play(struct link *L, int claim)
{
    const int port = claim ? frf_pad_order_claim(KEY(L)) : frf_pad_order_port(KEY(L));
    if (port < 0 || !L->shown) return;
    aga_virtual_joy_set(port, L->joy, L->buttons & 1);
    aga_virtual_pad_buttons(port, L->buttons);
}
void frf_bt_republish(void) { for (int i = 0; i < LINKS; i++) if (links[i].h != 0xffff && links[i].shown) play(&links[i], 0); }
static void pads_text(void)
{
    const char *s[2] = { "", "" };
    int n = 0, known = 0;
    for (int i = 0; i < LINKS; i++) { if (bonds[i].used) known++; if (links[i].h != 0xffff && links[i].play && n < 2) s[n++] = bonds[links[i].bond].name; }
    if (n) show(1, s[0], n > 1 ? " + " : "", s[1]);
    else show(1, known ? "Paired, switched off" : "None", 0, 0);
}
static void gone(struct link *L, int why)
{
    const int shown = L->shown;
    if (L->play) show(0, L->reports ? "The pad left" : "The pad left, no input came", hex2(why), 0);
    L->why = (uint8_t)why;
    L->shown = L->play = 0; L->joy = 0; L->buttons = 0; L->h = 0xffff;
    if (shown) frf_pad_order_release(KEY(L));
    pads_text();
}

/* ---- HID: the inputs of the report map, and a report ---- */
static int classify(unsigned page, unsigned u, uint8_t *idx)
{
    *idx = 0;
    if (page == 9 && u >= 1 && u <= 32) { *idx = u - 1; return W_BTN; }
    if (page == 1) return u == 0x30 ? W_X : u == 0x31 ? W_Y : u == 0x39 ? W_HAT : W_NONE;
    return W_NONE;
}
static void hid_parse(struct link *L, const uint8_t *m, int n)
{
    unsigned page = 0, usages[16], umin = 0, umax = 0, nu = 0, ranged = 0, npos = 0, rsize = 0, rcount = 0, rid = 0;
    int32_t lmin = 0, lmax = 0;
    uint8_t pid[8]; uint16_t ppos[8];
    L->nf = 0;
    for (int i = 0; i < n;) {
        const uint8_t b = m[i];
        if (b == 0xfe) { i += 3 + (i + 1 < n ? m[i + 1] : 0); continue; }
        const int sz = (b & 3) == 3 ? 4 : b & 3, type = b >> 2 & 3, tag = b >> 4;
        uint32_t v = 0;
        for (int k = 0; k < sz && i + 1 + k < n; k++) v |= (uint32_t)m[i + 1 + k] << 8 * k;
        const int32_t sv = sz == 1 ? (int8_t)v : sz == 2 ? (int16_t)v : (int32_t)v;
        i += 1 + sz;
        if (type == 1) switch (tag) {
            case 0: page = v; break;
            case 1: lmin = sv; break;
            case 2: lmax = lmin < 0 ? sv : (int32_t)v; break;
            case 7: rsize = v; break;
            case 8: rid = v; break;
            case 9: rcount = v; break;
        } else if (type == 2) {
            if (tag == 0 && nu < 16) usages[nu++] = v & 0xffff;
            else if (tag == 1) { umin = v; ranged = 1; }
            else if (tag == 2) umax = v;
        } else if (type == 0) {
            if (tag == 8) {
                unsigned p;
                if (rsize > 64 || rcount > 512) return;
                for (p = 0; p < npos && pid[p] != rid; p++) ;
                if (p == npos && npos < 8) { pid[npos] = rid; ppos[npos++] = 0; }
                const unsigned pos = p < 8 ? ppos[p] : 0;
                if (p < 8 && !(v & 1) && (v & 2))
                    for (unsigned k = 0; k < rcount && L->nf < FIELDS; k++) {
                        const unsigned u = nu ? usages[k < nu ? k : nu - 1] : ranged ? (umin + k <= umax ? umin + k : umax) : 0;
                        uint8_t idx;
                        const int w = classify(page, u, &idx);
                        if (w == W_NONE || !rsize || rsize > 32) continue;
                        L->f[L->nf++] = (struct field){ rid, w, idx, rsize, pos + k * rsize, lmin, lmax };
                    }
                if (p < 8) ppos[p] = pos + rsize * rcount;
            }
            nu = 0; ranged = 0;
        }
    }
}
static int32_t bits(const uint8_t *d, int n, unsigned pos, unsigned size, int sgn)
{
    uint32_t v = 0;
    for (unsigned k = 0; k < size; k++) { const unsigned p = pos + k; if ((int)(p >> 3) < n && d[p >> 3] >> (p & 7) & 1) v |= 1u << k; }
    if (sgn && size < 32 && v >> (size - 1) & 1) v |= ~0u << size;
    return (int32_t)v;
}
static void report(struct link *L, unsigned handle, const uint8_t *d, int n)
{
    int r, x = 0, y = 0, hat = -1, any = 0;
    uint32_t btn = 0;
    for (r = 0; r < L->nrep && L->rep_h[r] != handle; r++) ;
    if (r == L->nrep) return;
    for (int i = 0; i < L->nf; i++) {
        const struct field *f = &L->f[i];
        if (f->id != L->rep_id[r]) continue;
        const int32_t v = bits(d, n, f->bit, f->size, f->lmin < 0);
        const int64_t span = (int64_t)f->lmax - f->lmin;
        if (f->what == W_BTN) { any = 1; if (v) btn |= 1u << f->idx; }
        else if (f->what == W_HAT) { any = 1; hat = v >= f->lmin && v - f->lmin < 8 ? v - f->lmin : -1; }
        else if (span > 0) { const int a = (int)(((int64_t)v - f->lmin) * 254 / span) - 127; any = 1; if (f->what == W_X) x = a; else y = a; }
    }
    if (!any) return;                           /* the Xbox button and the battery have reports of their own */
    if (!L->reports++) show(0, "Connected, it works", 0, 0);
    static const uint8_t dirs[8] = { 1, 1 | 8, 8, 8 | 2, 2, 2 | 4, 4, 4 | 1 };       /* up 1, down 2, left 4, right 8 */
    unsigned m = hat >= 0 ? dirs[hat] : 0;
    m |= (y < -45 ? 1u : 0u) | (y > 45 ? 2u : 0u) | (x < -45 ? 4u : 0u) | (x > 45 ? 8u : 0u);
    if ((m & 3) == 3) m &= ~3u;
    if ((m & 12) == 12) m &= ~12u;
    const int up = m & 1, down = m >> 1 & 1, left = m >> 2 & 1, right = m >> 3 & 1;
    const uint16_t joy = (uint16_t)((left ? 0x200 : 0) | (left ^ up ? 0x100 : 0) | (right ? 2 : 0) | (right ^ down ? 1 : 0));
    /* LE pads number their buttons A 1, B 2, X 4, Y 5, LB 7, RB 8. As on USB: A or a shoulder fires, B 2nd, X 3rd */
    const uint32_t out = (btn & 0xc1 ? 1u : 0) | (btn & 2 ? 2u : 0) | (btn & 8 ? 4u : 0) | (btn & 0x10 ? 8u : 0);
    if (L->shown && joy == L->joy && out == L->buttons) return;
    L->joy = joy; L->buttons = out; L->shown = 1;
    play(L, 1);
}

/* ---- L2CAP's fixed channels: ATT 4, signalling 5, SMP 6 ---- */
static void l2(struct link *L, unsigned cid, const uint8_t *d, int n)
{
    if (n <= 0) return;
    if (cid == 4) {
        const uint8_t op = d[0];
        if (op == 0x1b || op == 0x1d) {
            if (n >= 3 && L->play) report(L, d[1] | d[2] << 8, d + 3, n - 3);
            if (op == 0x1d) { const uint8_t c = 0x1e; send(L, 4, &c, 1); }
            return;
        }
        if (op == 2) { const uint8_t r[3] = { 3, 23, 0 }; send(L, 4, r, 3); return; }
        if (op == 0x52 || op == 0xd2) return;
        if (!(op & 1)) { const uint8_t r[5] = { 1, op, n >= 3 ? d[1] : 0, n >= 3 ? d[2] : 0, 0x0a }; send(L, 4, r, 5); return; }   /* we serve nothing */
        if (n > (int)sizeof L->att) n = sizeof L->att;
        memcpy(L->att, d, n); L->att_len = n;
    } else if (cid == 6) {
        if (d[0] == 6 && n >= 17) { memcpy(L->nb.ltk, d + 1, 16); L->keys |= 1; return; }
        if (d[0] == 7 && n >= 11) { L->nb.ediv = d[1] | d[2] << 8; memcpy(L->nb.rnd, d + 3, 8); L->keys |= 2; return; }
        if (d[0] == 8 && n >= 17) { memcpy(L->nb.irk, d + 1, 16); L->nb.has_irk = 1; return; }
        if (d[0] == 9 && n >= 8) { L->id_type = d[1]; memcpy(L->id_addr, d + 2, 6); L->has_id = 1; return; }
        if (d[0] == 0x0a || d[0] == 0x0b) return;
        if (n > (int)sizeof L->smp) n = sizeof L->smp;
        if (L->nq < 3) { memcpy(L->smpq[L->nq], d, n); L->smpqn[L->nq++] = n; }
    } else if (cid == 5 && n >= 12 && d[0] == 0x12) {                   /* its connection parameters: as it asks */
        const uint8_t r[6] = { 0x13, d[1], 2, 0, 0, 0 };
        const uint8_t c[14] = { L->h & 0xff, L->h >> 8, d[4], d[5], d[6], d[7], d[8], d[9], d[10], d[11], 0, 0, 0, 0 };
        send(L, 5, r, 6); cmd(0x2013, c, 14);
    }
}
static void acl_in(const uint8_t *a, int n)
{
    struct link *L = by_h((a[0] | a[1] << 8) & 0xfff);
    const int pb = a[1] >> 4 & 3;
    const uint8_t *d = a + 4;
    if (!L) return;
    if (pb == 2 || pb == 0) {
        if (n < 4) return;
        L->l2need = d[0] | d[1] << 8; L->l2cid = d[2] | d[3] << 8;
        L->l2len = n - 4 > (int)sizeof L->l2 ? (int)sizeof L->l2 : n - 4;
        memcpy(L->l2, d + 4, L->l2len);
    } else if (pb == 1 && L->l2need >= 0) {
        const int m = L->l2len + n > (int)sizeof L->l2 ? (int)sizeof L->l2 - L->l2len : n;
        memcpy(L->l2 + L->l2len, d, m); L->l2len += m;
    }
    if (L->l2need > (int)sizeof L->l2) { L->l2need = -1; return; }
    if (L->l2need >= 0 && L->l2len >= L->l2need) { const int k = L->l2need; L->l2need = -1; l2(L, L->l2cid, L->l2, k); }
}

/* ---- adverts and what else comes by itself ---- */
static int ours(const struct bond *b, int at, const uint8_t *a)
{
    if (!b->used) return 0;
    if (!memcmp(b->a, a, 6) && b->atype == at) return 1;
    if (!b->has_irk || at != 1 || (a[5] & 0xc0) != 0x40) return 0;      /* a private address, made with its IRK? */
    uint8_t r[16], o[16];
    memset(r, 0, 16); memcpy(r, a + 3, 3);
    smp_e(b->irk, r, o);
    return !memcmp(o, a, 3);
}
static void adverts(void)
{
    const uint8_t *r = ev + 2;
    for (int k = 0; k < ev[1]; k++) {
        if (r - ev + 10 > ev_len || r - ev + 10 + r[8] > ev_len) return;
        const int type = r[0], at = r[1] & 1, dl = r[8];
        const uint8_t *a = r + 2, *ad = r + 9;
        const int8_t rssi = (int8_t)ad[dl];
        r = ad + dl + 1;
        int known = 0;
        for (int i = 0; i < LINKS; i++) if (ours(&bonds[i], at, a)) {
            known = 1;
            int up = 0;
            for (int j = 0; j < LINKS; j++) up |= links[j].h != 0xffff && links[j].bond == i;
            if (!up && want < 0 && (int32_t)(now() - bonds[i].wait) >= 0) { memcpy(bonds[i].a, a, 6); bonds[i].atype = at; want = i; }
        }
        if (!collect || type == 1 || (known && !collect)) continue;
        char name[24] = "";
        int pad = 0, no = 0;
        for (int p = 0; p + 1 < dl;) {
            const int l = ad[p], t = ad[p + 1];
            const uint8_t *v = ad + p + 2;
            if (!l || p + 1 + l > dl) break;
            if (t == 9 || (t == 8 && !name[0])) { const int m = l - 1 < 23 ? l - 1 : 23; memcpy(name, v, m); name[m] = 0; }
            if (t == 0x19 && l >= 3) { const unsigned ap = v[0] | v[1] << 8; pad |= ap == 0x3c3 || ap == 0x3c4; no |= ap == 0x3c1 || ap == 0x3c2; }
            p += l + 1;
        }
        if (strstr(name, "Xbox") || strstr(name, "ontroller") || strstr(name, "amepad")) pad = 1;
        int i;
        for (i = 0; i < ncand && (memcmp(cand[i].a, a, 6) || cand[i].atype != at); i++) ;
        if (i == ncand) { if (!pad || no || ncand == 8) continue; ncand++; memset(&cand[i], 0, sizeof cand[i]); memcpy(cand[i].a, a, 6); cand[i].atype = at; }
        cand[i].rssi = rssi; cand[i].pad = 1;
        if (name[0]) memcpy(cand[i].name, name, sizeof name);
    }
}
static void misc(void)
{
    if (ev_code == 5 && ev_len >= 4) { struct link *L = by_h((ev[1] | ev[2] << 8) & 0xfff); if (L) gone(L, ev[3]); }
    else if (ev_code == 8 && ev_len >= 4) { struct link *L = by_h((ev[1] | ev[2] << 8) & 0xfff); if (L) { L->enc = !ev[0] && ev[3] ? 1 : -1; L->enc_st = ev[0]; } }
    else if (ev_code == 0x3e && ev_len >= 2 && ev[0] == 2) adverts();
    else if (ev_code == 0x3e && ev_len >= 12 && ev[0] == 1) { pc_valid = 1; pc_status = ev[1]; pc_h = (ev[2] | ev[3] << 8) & 0xfff; }
}

/* ---- the long ways ---- */
static int att(struct link *L, const uint8_t *q, int n)
{
    L->att_len = -1;
    send(L, 4, q, n);
    WAIT(L->att_len >= 0 || L->h == 0xffff, 3000000u);
    return L->att_len;
}
static int smp(struct link *L, int code)
{
    WAIT(L->nq || L->h == 0xffff, 10000000u);
    if (!L->nq) return -1;
    L->smp_len = L->smpqn[0]; memcpy(L->smp, L->smpq[0], sizeof L->smp);
    L->nq--;
    for (int i = 0; i < L->nq; i++) { memcpy(L->smpq[i], L->smpq[i + 1], 72); L->smpqn[i] = L->smpqn[i + 1]; }
    return L->smp[0] == code ? L->smp_len : -1;
}
static void scan(int on, int active)
{
    uint8_t p[7] = { 0, 0 };
    if (scan_on) { call(0x200c, p, 2); scan_on = 0; }
    if (!on) return;
    /* pairing: active and all the time; waiting for a paired pad: passive, half of it */
    p[0] = active; p[1] = active ? 0x10 : 0x60; p[2] = 0; p[3] = active ? 0x10 : 0x30; p[4] = p[5] = p[6] = 0;
    if (call(0x200b, p, 7)) return;
    p[0] = 1; p[1] = 0;
    if (!call(0x200c, p, 2)) scan_on = active ? 2 : 1;
}
static struct link *connect(int bond, int at, const uint8_t *a)
{
    struct link *L = 0;
    for (int i = 0; i < LINKS && !L; i++) if (links[i].h == 0xffff) L = &links[i];
    if (!L) return 0;
    uint8_t p[25] = { 0x60, 0, 0x30, 0, 0, at, a[0], a[1], a[2], a[3], a[4], a[5], 0, 7, 0, 9, 0, 0, 0, 0xf4, 1 };   /* 8.75-11.25 ms, 5 s */
    pc_valid = 0;
    if (call(0x200d, p, 25)) return 0;
    WAIT(pc_valid, 6000000u);
    if (!pc_valid) {
        call(0x200e, 0, 0);
        WAIT(pc_valid, 1000000u);
        if (pc_valid && !pc_status) { const uint8_t q[3] = { pc_h & 0xff, pc_h >> 8, 0x13 }; call(0x0406, q, 3); }
        return 0;
    }
    if (pc_status) return 0;
    memset(L, 0, sizeof *L);
    L->h = pc_h; L->bond = bond; L->l2need = L->att_len = -1; L->pa[0] = at; memcpy(L->pa + 1, a, 6);
    return L;
}
static void drop(struct link *L)
{
    if (L->h == 0xffff) return;
    const uint8_t q[3] = { L->h & 0xff, L->h >> 8, 0x13 };
    call(0x0406, q, 3);
    WAIT(L->h == 0xffff, 3000000u);
    if (L->h != 0xffff) gone(L, 0xff);
}
static uint32_t rnd;
static void random16(uint8_t *o)
{
    uint8_t k[16], s[16];
    for (int i = 0; i < 16; i++) {
        uint64_t t; __asm__ volatile("isb; mrs %0, cntvct_el0":"=r"(t));
        const uint32_t v = (uint32_t)t ^ (rnd += 0x9e3779b9u ^ (uint32_t)(t << 13));
        s[i] = v ^ v >> 8 ^ v >> 16 ^ v >> 24; k[i] = myaddr[i % 6] ^ rnd >> (i & 7) ^ i;
        us(1 + (v & 3));
    }
    smp_e(k, s, o);
}
static int encrypt(struct link *L, const uint8_t *r8, unsigned ediv, const uint8_t *ltk)
{
    uint8_t q[28] = { L->h & 0xff, L->h >> 8 };
    memcpy(q + 2, r8, 8); q[10] = ediv & 0xff; q[11] = ediv >> 8; memcpy(q + 12, ltk, 16);
    L->enc = 0; L->enc_st = 0; step = 6;
    if (call(0x2019, q, 28)) return 0;
    WAIT(L->enc || L->h == 0xffff, 5000000u);
    return L->enc == 1;
}
static void c1(struct link *L, const uint8_t *k, const uint8_t *r, const uint8_t *preq, const uint8_t *pres, uint8_t *out)
{
    uint8_t p1[16], p2[16], t[16];
    p1[0] = 0; p1[1] = L->pa[0]; memcpy(p1 + 2, preq, 7); memcpy(p1 + 9, pres, 7);
    memcpy(p2, L->pa + 1, 6); memcpy(p2 + 6, myaddr, 6); memset(p2 + 12, 0, 4);
    for (int i = 0; i < 16; i++) t[i] = r[i] ^ p1[i];
    smp_e(k, t, t);
    for (int i = 0; i < 16; i++) t[i] ^= p2[i];
    smp_e(k, t, out);
}
/* Its identity, then ours. Xbox pads that are not given one stay in pairing mode, leave and come back for ever. */
static int give_id(struct link *L, const uint8_t *pres)
{
    uint8_t q[17];
    step = 7;
    if (pres[6] & 2) WAIT(L->has_id || L->h == 0xffff, 3000000u);
    if (pres[5] & 2) {
        q[0] = 8; memcpy(q + 1, my_irk, 16); send(L, 6, q, 17);
        q[0] = 9; q[1] = 0; memcpy(q + 2, myaddr, 6); send(L, 6, q, 8);
        WAIT(L->h == 0xffff, 200000u);
    }
    return L->h != 0xffff;
}
/* LE Secure Connections, just works (Core, Vol 3 Part H 2.3.5.6) */
static int pair_sc(struct link *L, const uint8_t *preq, const uint8_t *pres)
{
    static uint8_t sk[32], pk[64], ppk[64], dh[32];
    uint8_t na[16], nb[16], cb[16], chk[16], mac[16], ltk[16], a1[7], a2[7], e1[16], zero[16], q[65];
    memset(zero, 0, 16); step = 2;
    random16(sk); random16(sk + 16); sk[31] &= 0x7f;
    if (!p256_public(sk, pk)) return 0;
    q[0] = 0x0c; memcpy(q + 1, pk, 64); send(L, 6, q, 65);
    if (smp(L, 0x0c) < 65) return 0;
    memcpy(ppk, L->smp + 1, 64);
    if (!p256_dhkey(sk, ppk, dh)) return 0;
    step = 3;
    if (smp(L, 3) < 17) return 0;
    memcpy(cb, L->smp + 1, 16);
    random16(na); q[0] = 4; memcpy(q + 1, na, 16); send(L, 6, q, 17);
    if (smp(L, 4) < 17) return 0;
    memcpy(nb, L->smp + 1, 16);
    smp_f4(ppk, pk, nb, 0, chk);
    if (memcmp(chk, cb, 16)) return 0;
    step = 4;
    memcpy(a1, myaddr, 6); a1[6] = 0; memcpy(a2, L->pa + 1, 6); a2[6] = L->pa[0];
    smp_f5(dh, na, nb, a1, a2, mac, ltk);
    smp_f6(mac, na, nb, zero, preq + 1, a1, a2, e1);
    q[0] = 0x0d; memcpy(q + 1, e1, 16); send(L, 6, q, 17);
    if (smp(L, 0x0d) < 17) return 0;
    smp_f6(mac, nb, na, zero, pres + 1, a2, a1, chk);
    if (memcmp(chk, L->smp + 1, 16) || !encrypt(L, zero, 0, ltk)) return 0;
    memcpy(L->nb.ltk, ltk, 16); L->nb.ediv = 0; memset(L->nb.rnd, 0, 8);
    return give_id(L, pres);
}
static int pair_link(struct link *L)
{
    const uint8_t preq[7] = { 1, 3, 0, 9, 16, 2, 3 };                   /* no input, no output; bonding, SC; our IRK, its LTK and IRK */
    uint8_t pres[7], k[16], mr[16], sr[16], conf[16], sconf[16], chk[16], r[16], q[17];
    memset(k, 0, 16); L->nq = 0; step = 1;
    send(L, 6, preq, 7);
    if (smp(L, 2) < 7) return 0;
    memcpy(pres, L->smp, 7);
    if (pres[3] & 8) return pair_sc(L, preq, pres);
    random16(mr); c1(L, k, mr, preq, pres, conf);
    q[0] = 3; memcpy(q + 1, conf, 16); send(L, 6, q, 17);
    if (smp(L, 3) < 17) return 0;
    memcpy(sconf, L->smp + 1, 16);
    q[0] = 4; memcpy(q + 1, mr, 16); send(L, 6, q, 17);
    if (smp(L, 4) < 17) return 0;
    memcpy(sr, L->smp + 1, 16);
    c1(L, k, sr, preq, pres, chk);
    if (memcmp(chk, sconf, 16)) return 0;
    memcpy(r, mr, 8); memcpy(r + 8, sr, 8); smp_e(k, r, chk);
    memset(r, 0, 16);
    if (!encrypt(L, r, 0, chk)) return 0;
    WAIT((L->keys & 3) == 3 || L->h == 0xffff, 3000000u);
    return (L->keys & 3) == 3 && give_id(L, pres);
}
/* the HID service: its report map, the ID of every input report, notifications on */
static int hid_setup(struct link *L)
{
#define W16(p) ((unsigned)(p)[0] | (unsigned)(p)[1] << 8)
    static struct { uint16_t decl, val, uuid; uint8_t props; } ch[40];
    static uint8_t map[700];
    unsigned hs = 0, he = 0, start = 1;
    step = 8;
    int n, nch = 0;
    for (int guard = 0; guard < 40; guard++) {
        const uint8_t q[7] = { 0x10, start & 0xff, start >> 8, 0xff, 0xff, 0x00, 0x28 };
        if ((n = att(L, q, 7)) < 2 || L->att[0] != 0x11) break;
        const int l = L->att[1];
        unsigned last = 0;
        for (int i = 2; l >= 6 && i + l <= n; i += l) { if (l == 6 && W16(L->att + i + 4) == 0x1812 && !hs) { hs = W16(L->att + i); he = W16(L->att + i + 2); } last = W16(L->att + i + 2); }
        if (last == 0xffff || last < start) break;
        start = last + 1;
    }
    if (!hs) return 0;
    for (start = hs; start <= he && nch < 40;) {
        const uint8_t q[7] = { 8, start & 0xff, start >> 8, he & 0xff, he >> 8, 0x03, 0x28 };
        if ((n = att(L, q, 7)) < 2 || L->att[0] != 9 || L->att[1] < 7) break;
        const int l = L->att[1];
        const unsigned from = start;
        for (int i = 2; i + l <= n && nch < 40; i += l) {
            ch[nch].decl = W16(L->att + i); ch[nch].props = L->att[i + 2]; ch[nch].val = W16(L->att + i + 3); ch[nch].uuid = l == 7 ? W16(L->att + i + 5) : 0;
            start = ch[nch++].decl + 1u;
        }
        if (start <= from) break;
    }
    for (int c = 0; c < nch; c++) {
        if (ch[c].uuid != 0x2a4b) continue;
        const uint8_t q[3] = { 0x0a, ch[c].val & 0xff, ch[c].val >> 8 };
        if ((n = att(L, q, 3)) < 1 || L->att[0] != 0x0b) continue;
        int ml = n - 1;
        memcpy(map, L->att + 1, ml);
        while (n - 1 == 22 && ml + 22 <= (int)sizeof map) {
            const uint8_t s[5] = { 0x0c, ch[c].val & 0xff, ch[c].val >> 8, ml & 0xff, ml >> 8 };
            if ((n = att(L, s, 5)) < 1 || L->att[0] != 0x0d) break;
            memcpy(map + ml, L->att + 1, n - 1); ml += n - 1;
        }
        hid_parse(L, map, ml);
        break;
    }
    L->nrep = 0;
    for (int c = 0; c < nch && L->nrep < 8; c++) {
        if (ch[c].uuid != 0x2a4d || !(ch[c].props & 0x10)) continue;
        const unsigned end = c + 1 < nch ? ch[c + 1].decl - 1u : he, v = ch[c].val + 1u;
        const uint8_t q[5] = { 4, v & 0xff, v >> 8, end & 0xff, end >> 8 };
        if ((n = att(L, q, 5)) < 2 || L->att[0] != 5 || L->att[1] != 1) continue;
        unsigned dh[8], du[8];
        int nd = 0, id = -1;
        for (int i = 2; i + 4 <= n && nd < 8; i += 4, nd++) { dh[nd] = W16(L->att + i); du[nd] = W16(L->att + i + 2); }
        for (int i = 0; i < nd; i++) if (du[i] == 0x2908) {
            const uint8_t s[3] = { 0x0a, dh[i] & 0xff, dh[i] >> 8 };
            if (att(L, s, 3) >= 3 && L->att[0] == 0x0b && L->att[2] == 1) id = L->att[1];
        }
        if (id < 0) continue;
        for (int i = 0; i < nd; i++) if (du[i] == 0x2902) { const uint8_t s[5] = { 0x12, dh[i] & 0xff, dh[i] >> 8, 1, 0 }; att(L, s, 5); }
        L->rep_h[L->nrep] = ch[c].val; L->rep_id[L->nrep++] = id;
    }
    if (L->h == 0xffff || !L->nrep || !L->nf) return 0;
    L->play = 1;
    pads_text();
    return 1;
#undef W16
}

static void do_pair(void)
{
    int slot = -1, best = -1;
    for (int i = LINKS - 1; i >= 0; i--) if (!bonds[i].used) slot = i;
    show(0, "Searching: hold the pad's button", 0, 0);
    ncand = 0; collect = 1;
    scan(1, 1);
    for (uint32_t t = now(), seen = 0, have = 0; now() - t < 40000000u && !ask_stop;) {
        pump(20000);
        if (ncand && !have) { have = 1; seen = now(); }
        if (have && now() - seen > 1200000u) break;                     /* its name comes a moment later */
    }
    collect = 0;
    scan(0, 0);
    if (ask_stop) { show(0, "Stopped", 0, 0); return; }
    for (int i = 0; i < ncand; i++) if (best < 0 || cand[i].rssi > cand[best].rssi) best = i;
    if (best < 0) { show(0, "No pad found", 0, 0); return; }
    struct cand *c = &cand[best];
    if (!c->name[0]) memcpy(c->name, "Gamepad", 8);
    for (int i = 0; i < LINKS; i++) if (ours(&bonds[i], c->atype, c->a)) {      /* paired before: its old key is worth nothing now */
        slot = i;
        for (int j = 0; j < LINKS; j++) if (links[j].h != 0xffff && links[j].bond == i) drop(&links[j]);
    }
    if (slot < 0) { show(0, "Two pads are paired: forget them", 0, 0); return; }
    show(0, "Pairing: ", c->name, 0);
    struct link *L = 0;
    for (int t = 0; t < 3 && !L; t++) L = connect(slot, c->atype, c->a);
    if (!L) { show(0, "It did not connect", hex2(pc_valid ? pc_status : 0), 0); return; }
    if (!pair_link(L)) {
        const int left = L->h == 0xffff, why = left ? L->why : L->smp[0] == 5 ? L->smp[1] : L->enc_st;
        static char at[24] = "Pairing failed, step 0";
        at[21] = '0' + step;
        drop(L); show(0, at, hex2(why), left ? " left" : 0); return;
    }
    struct bond b = L->nb;
    b.used = 1; b.atype = c->atype; memcpy(b.a, c->a, 6); memcpy(b.name, c->name, sizeof b.name);
    b.wait = now();
    bonds[slot] = b;
    if (!hid_setup(L)) { bonds[slot].used = 0; const int left = L->h == 0xffff; drop(L); show(0, left ? "It left while it was read" : "Paired, but no gamepad reports", left ? hex2(L->why) : 0, 0); return; }
    /* what came after the keys: its identity, for when it comes back */
    if (L->nb.has_irk) { memcpy(bonds[slot].irk, L->nb.irk, 16); bonds[slot].has_irk = 1; }
    if (L->has_id && (!L->id_type || (L->id_addr[5] & 0xc0) == 0xc0)) { memcpy(bonds[slot].a, L->id_addr, 6); bonds[slot].atype = L->id_type; }
    pads_text();
    if (L->h != 0xffff && !L->reports) show(0, "Connected, press a button", 0, 0);
}
static void reconnect(int i)
{
    struct bond *b = &bonds[i];
    scan(0, 0);
    for (int t = 0; t < 3; t++) {
        struct link *L = connect(i, b->atype, b->a);
        if (!L) continue;
        if (!encrypt(L, b->rnd, b->ediv, b->ltk)) {
            const int keys = L->enc_st == 5 || L->enc_st == 6;
            drop(L);
            if (!keys) continue;
            show(0, "It lost its key: pair it again", 0, 0);
            b->wait = now() + 20000000u;
            return;
        }
        if (hid_setup(L)) { if (!L->reports) show(0, "Back, press a button", 0, 0); return; }
        drop(L);
    }
    b->wait = now() + 2000000u;
}
static int radio_up(void)
{
    if (!dt_find_node("/soc/serial@7e201000/bluetooth")) { show(0, "This Pi has no radio", 0, 0); return 0; }
    show(0, "Starting", 0, 0);
    uart_up(pins_up() >= 4);
    for (uint32_t t = now(); now() - t < 5000u;) drain();
    ring_out = ring_in;
    int r = call(0x0c03, 0, 0);
    if (r) { ring_out = ring_in; r = call(0x0c03, 0, 0); }
    if (r) { show(0, r < 0 ? "The radio does not answer" : "Radio error", r < 0 ? 0 : hex2(r), 0); return 0; }
    of_node_t *o = dt_find_node("/soc/serial@7e201000/bluetooth");
    of_property_t *p = dt_find_property(o, "local-bd-address");
    if (p && p->op_value && p->op_length >= 6) {
        const uint8_t *a = p->op_value;
        if (a[0] | a[1] | a[2] | a[3] | a[4] | a[5]) call(0xfc01, a, 6);
    }
    if (!call(0x1009, 0, 0) && ev_len >= 10) memcpy(myaddr, ev + 4, 6);
    random16(my_irk);
    { static int once; if (!once) { once = 1; restore(); } }
    static const uint8_t mask[8] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x3f };
    static const uint8_t le[8] = { 0x1f };
    call(0x0c01, mask, 8);
    r = call(0x2001, le, 8);
    if (r) { show(0, "The radio has no LE", hex2(r & 0xff), 0); return 0; }
    show(0, "On, nothing connected", 0, 0);
    return 1;
}
static void work(void)
{
    for (int i = 0; i < LINKS; i++) links[i].h = 0xffff;
    pads_text();
    if (!radio_up()) for (;;) { ask_pair = 0; later(); }
    for (;;) {
        pump(20000);
        if (ask_forget) {
            for (int i = 0; i < LINKS; i++) { drop(&links[i]); bonds[i].used = 0; }
            ask_forget = 0; want = -1; pads_text(); show(0, "On, nothing connected", 0, 0);
        }
        if (ask_pair) { pairing = 1; ask_pair = 0; do_pair(); pairing = 0; ask_stop = 0; want = -1; }
        if (want >= 0) { const int i = want; if (bonds[i].used) reconnect(i); want = -1; }
        int away = 0;
        for (int i = 0; i < LINKS; i++) if (bonds[i].used) {
            int up = 0;
            for (int j = 0; j < LINKS; j++) up |= links[j].h != 0xffff && links[j].bond == i;
            away |= !up;
        }
        if (away != (scan_on != 0)) scan(away, 0);
    }
}
/* frf_btcrypto.c, in the middle of its long sums: the radio of a Pi 3B has no RTS to wait with */
void frf_bt_breathe(void) { drain(); later(); }
void frf_bt_poll(void)
{
    if (!co_mine) {
        uint64_t *f = (uint64_t *)(void *)(co_stack + sizeof co_stack - 176);
        f[11] = (uint64_t)(uintptr_t)work;      /* x30 */
        co_mine = f;
    } else drain();
    frf_bt_switch(&co_main, co_mine);
}
