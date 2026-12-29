/* Bus timing for the standalone machine, included by aga_glue.c.
 *
 * WHDLoad-Wrapper's settings were found on real A1200 buses. Here chip RAM is
 * mapped and cached, and registers answer as fast as the ARM can ask, so the
 * same settings ran programs far too fast. While such settings are active the
 * 68k's chip RAM goes through the abort handler and every access takes as long
 * as on the A1200: a longword of chip RAM or a custom register 558 ns, a CIA
 * access one E clock. Everything else keeps full speed.
 *
 * Same rules as the Pi 5 (P126) and the H6. All of it runs on the 68k's core. */
extern uintptr_t aga_chip_base;
volatile int frf_paced;
volatile int frf_pacing_allowed = 1;            /* cmdline.txt: no_bus_pacing */
volatile int frf_blit_wait;                     /* JITCTRL2's BW, for the register trap */
static uint64_t frf_bus_free;
static uint32_t frf_slot_ticks, frf_eclk_ticks;
static int frf_pace_redirect;                   /* aga_chip_redirect as it was */

static void frf_bus_slot(unsigned n, int wr, uint32_t ticks)
{
    uint64_t t;
    while ((int64_t)((t = cntvct()) - frf_bus_free) < 0) __asm__ volatile("yield");
    frf_bus_free = t + (uint64_t)ticks * n;
    if (!wr) while ((int64_t)(cntvct() - frf_bus_free) < 0) __asm__ volatile("yield");
}
static inline void frf_pace_chip(uint64_t far, int size, int wr)
{
    frf_bus_slot((unsigned)(((far & 3u) + (uint64_t)size + 3u) >> 2), wr, frf_slot_ticks);
}
static inline void frf_pace_custom(int size, int wr)
{
    if (frf_paced) frf_bus_slot(size > 4 ? (unsigned)size / 4u : 1u, wr, frf_slot_ticks);
}
void frf_pace_cia(int wr) { if (frf_paced) frf_bus_slot(1u, wr, frf_eclk_ticks); }

/* BW: a write to the blitter's registers waits for the running blit, outside
 * the lock the chipset core needs to finish it, and never longer than a frame. */
static inline void frf_pace_blit(uint32_t reg, int size)
{
    if (!frf_blit_wait || reg >= 0x76u || reg + (unsigned)size <= 0x40u) return;
    if (!aga_blit_pending(aga) || (aga_peek_dmacon(aga) & 0x0240u) != 0x0240u) return;
    const uint64_t end = cntvct() + cntfrq() / 50u;
    while (aga_blit_pending(aga) && (int64_t)(cntvct() - end) < 0) __asm__ volatile("yield");
}

/* The 68k's core, between two units. w: 1 paced, 0 free. */
void frf_pace_set(int w, int blit)
{
    extern uint32_t overlay;
    frf_blit_wait = blit;
    if (!aga || !chip_va || !aga_enabled || !frf_pacing_allowed || overlay) w = 0;
    if (w == frf_paced) return;
    if (w) {
        const uint64_t f = cntfrq();
        frf_slot_ticks = (uint32_t)((f + 895500u) / 1791000u);
        frf_eclk_ticks = (uint32_t)((f + 354689u) / 709379u);
        frf_bus_free = cntvct();
        frf_pace_redirect = aga_chip_redirect;
        redirect_lo = 0; redirect_hi = chip_size;
        aga_code_chip_size = chip_size;
        __atomic_store_n(&aga_code_chip, chip_va, __ATOMIC_RELEASE);
        frf_paced = 1;
        aga_chip_redirect = 1;                  /* it answers before the mapping goes */
        __asm__ volatile("dsb ish" ::: "memory");
        mmu_unmap(0, chip_size);
    } else {
        if (!overlay)                           /* with the ROM at 0 the next OVL change maps it */
            mmu_map((uintptr_t)aga_chip_base, 0, chip_size,
                    MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_ATTR_CACHED, 0);
        __asm__ volatile("dsb ish; isb" ::: "memory");
        aga_chip_redirect = frf_pace_redirect;
        frf_paced = 0;
        aga_machine_code_overlay(overlay != 0); /* code reads as before */
    }
    kprintf("[PACE] chip RAM %s\n", w ? "at A1200 bus speed" : "at full speed");
}
