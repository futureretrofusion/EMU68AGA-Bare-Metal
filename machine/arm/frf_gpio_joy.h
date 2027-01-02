/* Two Amiga joysticks wired to the Pi's 40-pin header: plain switches, each from its pin to ground. Off until it is
 * switched on in F12 > Controllers. SPDX-License-Identifier: GPL-2.0-only
 * Included by aga_glue.c. The pins are looked at when the Amiga reads its ports, so nothing waits for the USB core and
 * they work with Neptune on as well. Only inputs and pull-ups are set here; a pin is never driven.
 *
 *              up  down left right fire  2nd  3rd        DB9 pin: 1 2 3 4 6 9 5, ground 8. Pin 7 (+5 V) stays free.
 * joystick 1:   4   17   27   22    5    6   13        the Amiga's port 2, where games look for player 1
 * joystick 2:  23   24   25   12   16   20   26        port 1, the mouse's */
#define GJ_BASE 0xf2200000ull
static const uint8_t gj_pin[2][7] = { { 23, 24, 25, 12, 16, 20, 26 }, { 4, 17, 27, 22, 5, 6, 13 } };     /* by Amiga port: 0, 1 */
static volatile int gj_on;
static volatile uint32_t gj_seen;              /* pins that have been open since it was switched on. One that never was is no joystick's: it does not count */
static uint32_t gj_rd(unsigned o) { return __builtin_bswap32(*(volatile uint32_t *)(GJ_BASE + o)); }
static void gj_wr(unsigned o, uint32_t v) { *(volatile uint32_t *)(GJ_BASE + o) = __builtin_bswap32(v); __asm__ volatile("dsb sy"); }
static uint32_t gj_levels(void)
{
    const uint32_t v = gj_rd(0x34);
    if (v & ~gj_seen) __atomic_fetch_or(&gj_seen, v, __ATOMIC_RELAXED);
    return v | ~gj_seen;
}
static void gj_wait(void)
{
    uint64_t f, a, b;
    __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f)); __asm__ volatile("isb; mrs %0, CNTVCT_EL0" : "=r"(a));
    do __asm__ volatile("isb; mrs %0, CNTVCT_EL0" : "=r"(b)); while (b - a < f / 100000u);
}
int frf_gpio_joy_on(void) { return gj_on; }
static void gj_setup(int on, int again)
{
    static uint32_t was[3];
    uint64_t f;
    __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
    if (on && !again) for (unsigned i = 0; i < 3; i++) was[i] = gj_rd(4 * i);
    for (unsigned k = 0; k < 14; k++) {
        const unsigned pin = gj_pin[k / 7][k % 7], r = 4 * (pin / 10), s = 3 * (pin % 10);
        const int up = on || pin < 9;                                   /* off: as at power-on, 0-8 up, the others down */
        gj_wr(r, (gj_rd(r) & ~(7u << s)) | (on ? 0u : was[pin / 10] & 7u << s));
        if (f > 20000000u) {                                            /* Pi 4 */
            const unsigned q = 0xe4 + 4 * (pin / 16), z = 2 * (pin % 16);
            gj_wr(q, (gj_rd(q) & ~(3u << z)) | (up ? 1u : 2u) << z);
        } else {                                                        /* Pi 3 */
            gj_wr(0x94, up ? 2u : 1u); gj_wait(); gj_wr(0x98, 1u << pin); gj_wait(); gj_wr(0x94, 0); gj_wr(0x98, 0);
        }
    }
    gj_wait();
}
void frf_gpio_joy_set(int on)
{
    on = !!on;
    if (on == gj_on) return;
    gj_on = 0;
    gj_setup(on, 0);
    gj_seen = 0;
    gj_on = on;
}
/* a pin that has read as pressed ever since it was switched on, or 0 */
static uint32_t gj_all(void) { uint32_t m = 0; for (unsigned k = 0; k < 14; k++) m |= 1u << gj_pin[k / 7][k % 7]; return m; }
int frf_gpio_joy_stuck(void)
{
    if (!gj_on) return 0;
    gj_levels();
    const uint32_t m = gj_all() & ~gj_seen;
    return m ? __builtin_ctz(m) : 0;
}
/* now and then: pins that are not open get their pull-ups once more, should something else have had them since */
void frf_gpio_joy_service(void)
{
    static uint64_t next; static int tries, was_on;
    uint64_t t, f;
    if (!gj_on) { was_on = 0; return; }
    __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f)); __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(t));
    if (!was_on) { was_on = 1; tries = 0; next = t + 2u * f; return; }
    if (tries >= 5 || t < next) return;
    next = t + 2u * f; tries++;
    if (gj_all() & ~gj_rd(0x34)) gj_setup(1, 1);
}
/* what is pressed on a port: bit 0 up, down, left, right, fire, 2nd, 3rd */
static unsigned gj_state(int port)
{
    if (!gj_on || aga_osd_is_open()) return 0;                          /* the menu is open: the Amiga sees none of it */
    const uint32_t v = gj_levels();
    unsigned m = 0;
    for (unsigned i = 0; i < 7; i++) if (!(v >> gj_pin[port][i] & 1u)) m |= 1u << i;
    return m;
}
static uint16_t gj_dat(unsigned m)
{
    const unsigned u = m & 1u, d = m >> 1 & 1u, l = m >> 2 & 1u, r = m >> 3 & 1u;
    return (uint16_t)(l << 9 | (l ^ u) << 8 | r << 1 | (r ^ d));
}
static uint16_t gj_pot(void)
{
    if (!gj_on) return 0;
    const unsigned a = gj_state(0), b = gj_state(1);
    return (uint16_t)((a & 0x20u ? 0x0400u : 0) | (a & 0x40u ? 0x0100u : 0) | (b & 0x20u ? 0x4000u : 0) | (b & 0x40u ? 0x1000u : 0));
}
