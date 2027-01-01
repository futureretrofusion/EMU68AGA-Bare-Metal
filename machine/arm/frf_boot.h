/* The drive the Amiga starts from, and stopping it for a while.
 * SPDX-License-Identifier: GPL-2.0-only
 * Included by aga_glue.c.
 *
 * Boot drive: the ROM reports when its "strap" is about to go through
 * expansion.library's MountList (frf_kick.c puts that in). The 68k stands still
 * in that write, on core 0, so the list can be read and put in another order.
 * With F12 pressed while the Pi started, or the menu open, it stands there until
 * the menu is closed.
 *
 * Pause: the 68k's core waits between two instructions, this one (3) stops the
 * chipset, goes on showing the last picture and minds the keys and the menu.
 */
#include "frf_kick.h"
#include "frf_boot_list.h"
static void off_service(void);                  /* frf_machine.h */
extern volatile int frf_off;

static struct frf_boot_drive boot_drive[FRF_BOOT_DRIVES];
static volatile int boot_drives, boot_hold;
static char boot_first[FRF_BOOT_NAME];           /* "": as the drives' own priorities say */
volatile int frf_paused;
static volatile int pause_held;

/* a longword of the guest's memory; none there: 0. The MMU says whether it is. */
static uint8_t *boot_at(uint32_t a, uint32_t n)
{
    if (chip_va && a < chip_size && n <= chip_size - a) return (uint8_t *)chip_va + a;
    if (a < 0x200000u || a + n < a) return 0;
    for (int i = 0; i < 2; i++) {
        uint64_t par;
        __asm__ volatile("at s1e1r, %1; isb; mrs %0, PAR_EL1" : "=r"(par) : "r"((uint64_t)a + (i ? n - 1u : 0u)));
        if (par & 1u) return 0;
    }
    return (uint8_t *)(uintptr_t)a;
}

int frf_boot_drive_count(void) { return boot_drives; }
const char *frf_boot_drive_name(int i) { return i >= 0 && i < boot_drives ? boot_drive[i].name : ""; }
const char *frf_boot_first(void) { return boot_first; }
void frf_boot_set_first(const char *s)
{
    int i = 0;
    for (; s[i] && i < FRF_BOOT_NAME - 1; i++) boot_first[i] = s[i];
    boot_first[i] = 0;
}
int frf_boot_holding(void) { return boot_hold; }
/* The ROM is on its way from a reset to its strap: it has yet to look at the mouse buttons for Early Startup */
static volatile uint64_t rom_from;
void frf_boot_rom_starts(void) { __atomic_store_n(&rom_from, cntvct(), __ATOMIC_RELEASE); }
int frf_boot_rom_starting(void) { uint64_t t = __atomic_load_n(&rom_from, __ATOMIC_ACQUIRE); return t && cntvct() - t < 8u * cntfrq(); }

/* core 0, inside the 68k's write */
void frf_boot_strap(void)
{
    extern int frf_native_boot_menu_wanted(void), frf_vcia_guest_soft_reset_pending(void);
    int n = frf_boot_list_read(boot_at, boot_drive), k = 0;
    rom_from = 0;
    for (int i = 0; i < n; i++) {                /* the floppy has a line of its own in the menu */
        const char *s = boot_drive[i].name;
        if (!(s[0] == 'D' && s[1] == 'F' && s[2] >= '0' && s[2] <= '3' && !s[3])) boot_drive[k++] = boot_drive[i];
    }
    boot_drives = k;
    kprintf("[BOOT] strap: %d drives, first \"%s\"\n", (int)boot_drives, boot_first);
    int want = frf_native_boot_menu_wanted();
    if (want || aga_osd_is_open()) {
        uint64_t from = cntvct();
        int seen = 0;
        __atomic_store_n(&boot_hold, want ? 2 : 1, __ATOMIC_RELEASE);        /* 2: core 3 opens the menu */
        while (!frf_vcia_guest_soft_reset_pending()) {
            if (aga_osd_is_open()) seen = 1;
            else if (seen || cntvct() - from > 5u * cntfrq()) break;
            __asm__ volatile("yield");
        }
        __atomic_store_n(&boot_hold, 0, __ATOMIC_RELEASE);
        if (frf_vcia_guest_soft_reset_pending()) return;
    }
    if (boot_first[0] && !frf_boot_list_first(boot_at, boot_first)) kprintf("[BOOT] \"%s\" is not there\n", boot_first);
}
int frf_boot_menu_due(void)                      /* core 3 */
{
    int two = 2;
    return aga_osd_keyboard_active() && __atomic_compare_exchange_n(&boot_hold, &two, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}
void aga_forget_execbase(void) { if (chip_va && chip_size > 8u) *(volatile uint32_t *)((uintptr_t)chip_va + 4u) = 0; }

/* CPU1: what stands and falls with AmigaOS - ExecBase, and the interrupts its timers and USB driver need. Read only. */
void frf_os_signs(uint32_t *exec, int *irqs)
{
    uint16_t e = aga_enabled ? aga_custom_rget(aga, INTENAR) : 0;
    *exec = chip_va && chip_size > 8u ? *(volatile uint32_t *)((uintptr_t)chip_va + 4u) : 0;
    *irqs = (e & 0x6000u) == 0x6000u;
}
/* CPU1: where a true ExecBase counts the tasks it starts (DispCount). It moves many times a second while AmigaOS lives,
 * and stands still when a game has the machine, whatever that does with address 4 and the interrupts. 0: no ExecBase */
const volatile uint32_t *frf_os_beat_at(uint32_t exec)
{
    extern uintptr_t mmu_virt2phys(uintptr_t);
    const volatile uint8_t *p;
    if ((exec & 1u) || exec < 0x400u || !chip_va) return 0;
    if (exec + 0x280u <= chip_size) p = (const volatile uint8_t *)((uintptr_t)chip_va + exec);
    else {
        const uintptr_t a = mmu_virt2phys(exec), b = mmu_virt2phys((uintptr_t)exec + 0x280u);
        if (!a || b != a + 0x280u || a >= 0x3f000000u) return 0;
        p = (const volatile uint8_t *)(0xffffff9000000000ull + a);
    }
    const uint32_t chk = ((uint32_t)*(const volatile uint16_t *)(p + 0x26) << 16) | *(const volatile uint16_t *)(p + 0x28);
    return chk == ~exec ? (const volatile uint32_t *)(p + 0x11c) : 0;
}
/* ---- pause */
void frf_pause(int on)
{
    if ((on && (!aga_enabled || boot_hold)) || (!on && frf_off == 3)) return;
    __atomic_store_n(&frf_paused, on, __ATOMIC_RELEASE);
    if (on) emu68_raise_snap();
    __asm__ volatile("dsb ish; sev" ::: "memory");
}
/* the 68k's core, between two instructions */
void frf_pause_wait(void)
{
    while (__atomic_load_n(&frf_paused, __ATOMIC_ACQUIRE) || __atomic_load_n(&pause_held, __ATOMIC_ACQUIRE))
        __asm__ volatile("yield");
}
static struct { const uint32_t *frame; int native, lines, data, x0, x1, y0, y1; uint32_t vbr; uint64_t copper; } shown;
/* core 3, no lock held: how long it was, in ticks */
static uint64_t pause_run(void)
{
    extern void frf_vcia_input_service(void);
    uint64_t from = cntvct(), at = from, fr = cntfrq();
    __atomic_store_n(&pause_held, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&frf_paused, __ATOMIC_ACQUIRE) && aga_enabled) {
        frf_vcia_input_service();
        aga_hdmi_silence();
        off_service();
        if (cntvct() - at < fr / 50) { __asm__ volatile("yield"); continue; }
        at = cntvct();
        if (shown.frame) aga_video_present(shown.frame, shown.native, shown.vbr, shown.copper, shown.lines, shown.data, shown.x0, shown.x1, shown.y0, shown.y1);
    }
    return cntvct() - from;
}
