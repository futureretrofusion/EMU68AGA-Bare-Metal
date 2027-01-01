/* SPDX-License-Identifier: GPL-2.0-only
 * What the keyboard asks for before Kickstart runs, as on the Pi 3
 * (frf_usb/native/frf_usb_native.c). */
#include <stdint.h>
#include "support.h"
/* Early Startup: both mouse buttons are held for Kickstart while it looks at them. */
static volatile uint8_t early_requested,guest_started;
static volatile uint64_t early_deadline;
static uint64_t early_now(void) { uint64_t t; __asm__ volatile("mrs %0, CNTVCT_EL0":"=r"(t)); return t; }
void frf_native_early_startup_now(void)
{
    uint64_t hz; __asm__ volatile("mrs %0, CNTFRQ_EL0":"=r"(hz));
    __atomic_store_n(&early_deadline,early_now()+hz*12u,__ATOMIC_RELEASE);
}
extern int frf_boot_rom_starting(void); extern void frf_boot_rom_starts(void);
int frf_native_early_startup_request(void)
{
    if(__atomic_load_n(&guest_started,__ATOMIC_ACQUIRE)){
        if(!frf_boot_rom_starting())return 0;                   /* in time until the ROM goes on to its strap */
        frf_native_early_startup_now();
        return 1;
    }
    if(!early_requested)kprintf("[USB] Ctrl+Shift+F12: Early Startup requested\n");
    early_requested=1;
    return 1;
}
static volatile uint8_t menu_requested;
int frf_native_boot_menu_request(void)
{
    if(__atomic_load_n(&guest_started,__ATOMIC_ACQUIRE))return 0;
    menu_requested=1;
    return 1;
}
int frf_native_boot_menu_asked(void) { return __atomic_load_n(&menu_requested,__ATOMIC_ACQUIRE); }
int frf_native_boot_menu_wanted(void) { return __atomic_exchange_n(&menu_requested,0u,__ATOMIC_ACQ_REL); }
void frf_usb_guest_start(void)
{
    uint64_t hz; __asm__ volatile("mrs %0, CNTFRQ_EL0":"=r"(hz));
    if(early_requested)__atomic_store_n(&early_deadline,early_now()+hz*12u,__ATOMIC_RELEASE);
    frf_boot_rom_starts();
    __atomic_store_n(&guest_started,1u,__ATOMIC_RELEASE);
}
int frf_usb_early_startup_active(void)
{
    const uint64_t d=__atomic_load_n(&early_deadline,__ATOMIC_ACQUIRE);
    return d && (int64_t)(d-early_now())>0;
}

/* ---- what the menu asks of the USB core ---- */
#include "frf_greaseweazle.h"
extern volatile uint32_t frf_r76_usb_mouse_count;
volatile uint32_t frf_mouse_clicks[2];           /* left and right presses that arrived */
void frf_pi4_mouse_seen(unsigned buttons)
{
    static unsigned before;
    const unsigned pressed=buttons&~before;
    before=buttons;
    if(pressed&1u)__atomic_add_fetch(&frf_mouse_clicks[0],1u,__ATOMIC_RELAXED);
    if(pressed&2u)__atomic_add_fetch(&frf_mouse_clicks[1],1u,__ATOMIC_RELAXED);
}
uint32_t frf_tinyusb_mice(void) { return __atomic_load_n(&frf_r76_usb_mouse_count,__ATOMIC_ACQUIRE); }
void frf_tinyusb_mouse_identity_stats(uint32_t *id,uint32_t *eligible)
{
    extern int frf_xhci_host_native_info(uint32_t index,uint32_t *proto,uint32_t *iface);
    extern int frf_xhci_host_native_identity(uint32_t index,uint32_t *vid,uint32_t *pid,uint32_t *report_len);
    *id=0; *eligible=0;
    for(uint32_t i=0;i<8u;i++){
        uint32_t proto=0,iface=0,vid=0,pid=0,len=0;
        if(!frf_xhci_host_native_info(i,&proto,&iface) || proto!=2u)continue;
        if(frf_xhci_host_native_identity(i,&vid,&pid,&len))*id=(vid&0xffffu)<<16|(pid&0xffffu);
        *eligible=1; return;
    }
}
/* A Greaseweazle is a serial (CDC) device; the Pi 4's USB driver has none yet. */
void frf_gw_get(struct frf_gw_state *s) { *s=(struct frf_gw_state){0}; }
const char *frf_gw_error_text(int e) { (void)e; return "Not on the Pi 4 yet"; }
int  frf_gw_start(int w,int u,uint8_t *i,uint8_t *f) { (void)w; (void)u; (void)i; (void)f; return 0; }
void frf_gw_cancel(void) {}
