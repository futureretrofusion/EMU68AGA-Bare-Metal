#ifndef FRF_BOOT_PROFILE_H
#define FRF_BOOT_PROFILE_H
#include <stdint.h>
enum frf_usb_mark_id {
    U_START, U_CAL, U_PCIE, U_FW, U_CAPS, U_CTRL, U_ROOT_RESET,
    U_ROOT_ADDR, U_ROOT_CFG, U_HUB_POWER, U_HUB_STATUS, U_HUB_DONE,
    U_SCAN, U_HID, U_MSC, U_READY, U_COUNT
};
enum frf_pcie_mark_id {
    P_ENTRY,P_DT,P_LINK_TEST,P_LINK_READY,P_BRIDGE_DONE,P_ROOT_DONE,
    P_EP_ID,P_EP_DISABLED,P_BAR_SIZE,P_BAR_PROGRAM,P_EP_ENABLE,P_DONE,
    P_PERST_RELEASE,P_SETTLE_DONE,P_RESET_ASSERTED,P_RESET_WAIT_DONE,P_SERDES_WAKE,P_SERDES_WAIT_DONE,P_COUNT
};
enum frf_pcie_op_id { P_MMIO_R,P_MMIO_W,P_CFG_R32,P_CFG_W32,P_CFG_R16,P_CFG_W16,P_OP_COUNT };
enum frf_usb_total_id {
    U_INLINE_MSC, U_EXT_HUB, U_PORT1, U_PORT2, U_PORT3, U_PORT4, U_TOTAL_COUNT
};
#if defined(FRF_BOOT_POST) && defined(FRF_VIRTUAL_AGA) && defined(FRF_PI4_XHCI_HID)
extern uint64_t frf_pcie_ticks[P_COUNT],frf_pcie_op_max[P_OP_COUNT];
extern uint32_t frf_pcie_op_addr[P_OP_COUNT],frf_pcie_link_live;
extern uint64_t frf_pcie_trace_arm[6];
extern uint32_t frf_pcie_trace_bcm[6];
extern uint64_t frf_usb_prof_ticks[U_COUNT],frf_usb_prof_totals[U_TOTAL_COUNT];
static inline uint64_t frf_usb_prof_now(void)
{
    uint64_t t;
    __asm__ volatile("isb; mrs %0, cntvct_el0; isb" : "=r"(t) :: "memory");
    return t;
}
static inline void frf_pcie_mark(unsigned i)
{
    __atomic_store_n(&frf_pcie_ticks[i],frf_usb_prof_now(),__ATOMIC_RELEASE);
}
static inline void frf_pcie_op(unsigned i,uint32_t addr,uint64_t start)
{
    if(!start || __atomic_load_n(&frf_pcie_ticks[P_DONE],__ATOMIC_RELAXED))return;
    const uint64_t elapsed=frf_usb_prof_now()-start;
    if(elapsed>__atomic_load_n(&frf_pcie_op_max[i],__ATOMIC_RELAXED)){
        __atomic_store_n(&frf_pcie_op_addr[i],addr,__ATOMIC_RELAXED);
        __atomic_store_n(&frf_pcie_op_max[i],elapsed,__ATOMIC_RELEASE);
    }
}
static inline void frf_usb_prof_mark(unsigned i)
{
    __atomic_store_n(&frf_usb_prof_ticks[i],frf_usb_prof_now(),__ATOMIC_RELEASE);
}
static inline void frf_usb_prof_add(unsigned i,uint64_t t)
{
    if(i<U_TOTAL_COUNT && t)
        __atomic_fetch_add(&frf_usb_prof_totals[i],frf_usb_prof_now()-t,__ATOMIC_RELAXED);
}
struct frf_usb_prof_scope { unsigned index; uint64_t start; };
static inline void frf_usb_prof_close(struct frf_usb_prof_scope *p)
{ frf_usb_prof_add(p->index,p->start); }
#define FRF_USB_PROF_SCOPE(i) struct frf_usb_prof_scope prof_scope __attribute__((cleanup(frf_usb_prof_close)))={(i),frf_usb_prof_now()}
#else
#define frf_pcie_mark(i) ((void)0)
#define frf_pcie_op(i,a,t) ((void)(t))
#define frf_usb_prof_mark(i) ((void)0)
#define frf_usb_prof_now() ((uint64_t)0)
#define frf_usb_prof_add(i,t) ((void)(t))
#define FRF_USB_PROF_SCOPE(i) ((void)0)
#endif
#endif
