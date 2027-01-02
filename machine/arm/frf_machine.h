/* What Amiga it is: chipset, video standard, memory. And switching it off.
 * SPDX-License-Identifier: GPL-2.0-only
 * Included by aga_glue.c. The menu changes frf_machine_next; a reset takes it
 * over (frf_machine_apply, the 68k's core, with nothing of the 68k running). */
#include "frf_machine_set.h"
#include "mmu.h"

struct frf_machine frf_machine_next = { 0, 0, 2 }, frf_machine_now = { 0, 0, 2 };
int frf_machine_pending(void)
{
    return frf_machine_next.chipset != frf_machine_now.chipset || frf_machine_next.video != frf_machine_now.video ||
           frf_machine_next.chip != frf_machine_now.chip;
}
/* 1: memory looks different, the system in there must not be found again */
int frf_machine_apply(void)
{
    extern uint32_t aga_chip_size, overlay;
    extern void aga_video_rate(int hz60);
    if (!aga || !frf_machine_pending()) return 0;
    const struct frf_machine m = frf_machine_next;
    const int memory = m.chip != frf_machine_now.chip;
    lock();
    aga_set_machine(aga, m.chipset);
    aga_set_ntsc(aga, m.video != 0);
    if (m.chip != frf_machine_now.chip) {
        chip_size = 524288u << m.chip;
        aga_set_chip_size(aga, chip_size);
    }
    unlock();
    aga_video_rate(m.video == 1);
    if (m.chip != frf_machine_now.chip) {
        aga_chip_size = chip_size;
        aga_diag_set_chip(chip_va, chip_size);
        redirect_hi = chip_size;                 /* and nothing answers above it */
        mmu_unmap(0, 0x200000);
        overlay = 0;                             /* whoever resets next puts the ROM there */
    }
    frf_machine_now = m;
    kprintf("[MACHINE] %s, %s, chip RAM %u KB\n", frf_chipset_name[m.chipset], frf_video_name[m.video], (unsigned)(chip_size >> 10));
    return memory;
}
/* power-on: options of cmdline.txt, and the ROM is at 0 already */
void frf_machine_boot(void)
{
    extern uint32_t overlay;
    const int other = frf_machine_pending(), memory = frf_machine_apply();
    if (other && aga) { lock(); aga_reset(aga); unlock(); }      /* it takes PAL or NTSC from there: until RC65 only the first reset did that */
    if (!memory) return;
    if (!overlay) {
        mmu_map(0x00f80000u, 0, 0x00080000u, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
        overlay = 1;
    }
}

/* ---- switching off. The Amiga runs on without keys and mouse until nothing has
   been written or read for three seconds: by then its file systems have written
   what they had. Then it stands still, and the Pi can lose its power. */
volatile int frf_off;                            /* 0, 1 waiting, 2 still busy after half a minute, 3 done */
static uint64_t off_from, off_busy;
static int off_drives_busy(void)
{
    extern int frf_msc_quiet(void);
    const uint32_t emmc = LE32(*(volatile uint32_t *)0xF2300024ull), edm = LE32(*(volatile uint32_t *)0xF2202034ull) & 15u;
    return !frf_msc_quiet() || (emmc != 0xffffffffu && (emmc & 0x306u)) || edm > 1u;
}
void frf_switch_off(int on)
{
    if (!on) { if (frf_off == 1 || frf_off == 2) frf_off = 0; return; }
    if (frf_off == 2) { frf_off = 3; off_from = cntvct(); frf_pause(1); return; }        /* asked again: never mind */
    if (frf_off) return;
    frf_pause(0);
    off_from = off_busy = cntvct();
    frf_off = 1;
}
static void off_service(void)                    /* core 3, often */
{
    uint64_t now = cntvct(), f = cntfrq();
    if (!frf_off) return;
    if (frf_off == 3) {
        if (now - off_from > 15u * f) {          /* the firmware's "halt": screen off, LED only */
            volatile uint32_t *pm = (volatile uint32_t *)0xF2100000ull;
            pm[0x20 / 4] = LE32((LE32(pm[0x20 / 4]) & 0x00fffaaau) | 0x5a000555u);
            pm[0x24 / 4] = LE32(0x5a00000au);
            pm[0x1c / 4] = LE32((LE32(pm[0x1c / 4]) & 0x00ffffcfu) | 0x5a000020u);
            off_from = now;
        }
        return;
    }
    if (off_drives_busy()) off_busy = now;
    if (now - off_busy > 3u * f && now - off_from > 4u * f) { frf_off = 3; off_from = now; frf_pause(1); }
    else if (now - off_from > 30u * f) frf_off = 2;
}
