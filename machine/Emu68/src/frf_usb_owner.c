/* SPDX-License-Identifier: GPL-2.0-only
 * frf_usb_owner.h. The change is made on the way through a reset: our worker writes back what it owes the drives, lets
 * go of them and resets the controller; only then does the ROM's driver get to see it. There is no way back but
 * power-off - with it the menu has its keys again. */
#include <stdint.h>
#include "support.h"
#include "frf_usb_owner.h"
volatile int frf_usb_now, frf_usb_next;
int frf_lend_on __attribute__((weak));           /* frf_usb_lend.c, Pi 3; frf_xhci_lend.c, Pi 4 */
__attribute__((weak)) const char *frf_lend_text(void) { return 0; }
volatile int frf_lend_show __attribute__((weak));
volatile int frf_usb_listen __attribute__((weak)), frf_listen_held __attribute__((weak));
volatile uint32_t frf_listen_ms __attribute__((weak)), frf_listen_keys __attribute__((weak)), frf_lend_count[4] __attribute__((weak));
int frf_usb_may_pause(void) { return !frf_usb_now || frf_lend_on; }
static volatile uint32_t stop;                  /* 0 nothing, 1 asked, 2 CPU1 is at it, 3 done */
static uint64_t ticks(void) { uint64_t t; __asm__ volatile("isb; mrs %0, CNTVCT_EL0":"=r"(t)); return t; }
int frf_usb_pending(void) { return frf_usb_next != frf_usb_now; }
int frf_usb_stop_wanted(void) { return __atomic_load_n(&stop, __ATOMIC_ACQUIRE) == 1u; }
int frf_usb_stop_begin(void)
{
    uint32_t one = 1u;
    return __atomic_compare_exchange_n(&stop, &one, 2u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}
void frf_usb_stop_done(void) { __atomic_store_n(&stop, 3u, __ATOMIC_RELEASE); __asm__ volatile("dsb ish; sev"); }
void frf_usb_owner_apply(void)
{
    uint64_t f, from;
    if (frf_usb_now || !frf_usb_next) { frf_usb_next = frf_usb_now; return; }
    if (!frf_kick_usb(-1)) {
        kprintf("[USB] this ROM has no USB driver: ours goes on\n");
        frf_usb_next = 0;
        return;
    }
    __asm__ volatile("mrs %0, CNTFRQ_EL0":"=r"(f));
    __atomic_store_n(&stop, 1u, __ATOMIC_RELEASE);
    __asm__ volatile("dsb ish; sev");
    from = ticks();
    while (__atomic_load_n(&stop, __ATOMIC_ACQUIRE) != 3u) {
        uint32_t one = 1u;
        if (ticks() - from > 6u * f && __atomic_compare_exchange_n(&stop, &one, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            kprintf("[USB] our driver did not let go: it goes on\n");
            frf_usb_next = 0;
            return;
        }
        __asm__ volatile("yield");
    }
    frf_usb_now = 1;
    { extern void frf_show_usb(void); frf_show_usb(); }
    frf_kick_usb(1);
    frf_kick_keys(1);
    kprintf("[USB] handed to the ROM's driver\n");
}

/* hard disk files: the Pi 3's USB drives so far (frf_tinyusb_msc_bridge.c) */
__attribute__((weak)) int frf_msc_settled(void) { return 0; }
__attribute__((weak)) int frf_hdf_begin(unsigned k, unsigned unit) { (void)k; (void)unit; return 0; }
__attribute__((weak)) int frf_hdf_add(unsigned k, uint32_t lba, uint32_t n) { (void)k; (void)lba; (void)n; return 0; }
__attribute__((weak)) uint32_t frf_hdf_lba(unsigned k, uint32_t b) { (void)k; return b; }
__attribute__((weak)) int frf_hdf_end(unsigned k, int rdb, uint32_t type, int boot) { (void)k; (void)rdb; (void)type; (void)boot; return 0; }
__attribute__((weak)) void frf_hdf_drop(unsigned k) { (void)k; }
__attribute__((weak)) void frf_hdf_write(unsigned k, int on) { (void)k; (void)on; }
__attribute__((weak)) void frf_hdf_boot(unsigned k, int boot) { (void)k; (void)boot; }
unsigned __attribute__((weak)) frf_msc_mounted(void) { return 0; }
