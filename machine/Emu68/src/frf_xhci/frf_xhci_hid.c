#include <stdint.h>
#include "frf_sdlog.h"
#include "support.h"
#include "frf_xhci_host.h"
#include "frf_native_usb_input.h"
#include "frf_r23_keyboard_guard.h"
#include "frf_timebase.h"
#include "frf_boot_profile.h"
#ifdef FRF_PI4_BT
#include "../frf_bt/frf_bt.h"
#endif
#if defined(FRF_BOOT_POST) && defined(FRF_VIRTUAL_AGA) && defined(FRF_PI4_XHCI_HID)
uint64_t frf_usb_prof_ticks[U_COUNT],frf_usb_prof_totals[U_TOTAL_COUNT];
#endif
extern void aga_virtual_mouse_update(int dx, int dy, unsigned buttons);
#include "frf_usb_owner.h"
/* The ROM's USB stack is to have the controller: leave nothing pressed, no drive and no transfer behind. Does not return then. */
extern void frf_core1_service(void);                    /* arm/aga_hdmi.c */
static void frf_usb_let_go(void)
{
    extern void aga_virtual_joy_set(int,uint16_t,int),aga_virtual_pad_buttons(int,uint32_t);
    static const uint8_t none[8];
    if(!frf_usb_stop_wanted())return;
#if defined(FRF_PI4_USB_MASS_RO)
    extern void frf_pi4_um_service(void),frf_pi4_um_release(void);
    frf_pi4_um_release();
#endif
    if(!frf_usb_stop_begin())return;
    frf_native_usb_keyboard_report(none);
    aga_virtual_mouse_update(0,0,0u);
    for(int p=0;p<2;p++){aga_virtual_joy_set(p,0u,0);aga_virtual_pad_buttons(p,0u);}
    frf_xhci_host_stop();
    { extern void frf_xlend_begin(void); frf_xlend_begin(); }
    frf_usb_stop_done();
    for(;;){
        extern void frf_xlend_step(void);
        frf_xlend_step();                                      /* a game has the machine: the keys, mice and pads are ours */
        if(__atomic_exchange_n(&frf_native_usb_arm_reset_pending,0u,__ATOMIC_ACQ_REL)){ extern void aga_reboot(int); aga_reboot(0); }
#if defined(FRF_PI4_USB_MASS_RO)
        frf_pi4_um_service();                                  /* tells the Amiga's usbmass.device: no drives */
#endif
#ifdef FRF_PI4_BT
        frf_bt_poll();
#endif
        frf_core1_service();
        for(unsigned i=0;i<64u;i++)__asm__ volatile("yield");
    }
}
extern volatile uint8_t frf_usb_host_start_allowed;
extern volatile uint8_t frf_usb_boot_ready;
extern volatile uint8_t frf_usb_mouse_present;
extern volatile uint8_t frf_usb_mouse_seen;
extern volatile uint8_t frf_usb_mouse_buttons;
extern volatile uint32_t frf_usb_r54_attempts;
/* Dedicated cache-line aligned DMA buffer for HID report descriptors.
 * Never DMA into a CPU1 stack local: invalidation may destroy live frames. */
static uint8_t frf_native_pad_descriptor[512] __attribute__((aligned(64)));
extern void frf_post_usb_devices(unsigned kb, unsigned ms, unsigned gp, unsigned msc);
/* Pi3-compatible HID report-ID discovery for keyboard and mouse.
 * Parse HID short items and application collections, never guess that the
 * first byte is a report ID without descriptor evidence. */
static uint8_t frf_pi4_hid_report_id[8];
static uint8_t frf_pi4_hid_has_id[8];
static uint16_t frf_pi4_hid_vid[8],frf_pi4_hid_pid[8];
/* Report protocol must be negotiated individually; never change keyboard. */
static uint8_t frf_pi4_mouse_report_mode[8];
/* Class-control fallback is per-interface: do not touch HP/other mice. */
static uint8_t frf_pi4_mouse_3825_failed[8];
static uint8_t frf_pi4_mouse_report_iface[8];
volatile uint32_t frf_pi4_mouse_3825_good,frf_pi4_mouse_3825_bad;
volatile uint32_t frf_pi4_mouse_3825_fallbacks;

static uint8_t frf_pi4_hid_descriptor[512] __attribute__((aligned(64)));
static uint8_t frf_pi4_find_report_id(const uint8_t *desc,unsigned len,unsigned proto)
{
    unsigned page=0,usage=0,depth=0,active=0;
    uint8_t id=0;
    for(unsigned i=0;i<len;) {
        unsigned b=desc[i++];
        if(b==0xfeu) { if(i+2u>len)break;unsigned n=desc[i];i+=2u;
            if(n>len-i)break;
            i+=n;
            continue; }
        unsigned size=b&3u;if(size==3u)size=4u;
        if(size>len-i)break;
        unsigned value=0;for(unsigned j=0;j<size;j++)value|=(unsigned)desc[i+j]<<(j*8u);
        i+=size;
        unsigned type=(b>>2u)&3u,tag=(b>>4u)&15u;
        if(type==1u && tag==0u)page=value;
        else if(type==2u && tag==0u)usage=value;
        else if(type==0u && tag==10u) {
            if(depth==0u)active=(value==1u && page==1u &&
                                usage==(proto==1u?6u:2u));
            ++depth;
        } else if(type==0u && tag==12u) {
            if(depth)--depth;
            if(!depth)active=0;
        } else if(type==1u && tag==8u && active && value && value<256u) {
            id=(uint8_t)value;break;
        }
    }
    return id;
}
/* R91 sticky USB gamepad VID:PID, report descriptor and live input diag. */
volatile uint32_t frf_r91_last_pad_vidpid;
volatile uint32_t frf_r91_pad_desc_expected,frf_r91_pad_desc_received;
volatile uint32_t frf_r91_pad_candidate,frf_r91_pad_ready;
volatile uint32_t frf_r91_pad_status,frf_r91_last_pad_report;
volatile uint32_t frf_r91_last_pad_report_bytes,frf_r91_pad_accepted;
/* R127 legacy: first four raw HID bytes (little-endian) and the number
 * of protocol-zero packets, including packets rejected by the parser. */
volatile uint32_t frf_r127_legacy_report_word;
volatile uint32_t frf_r127_legacy_report_rx;
volatile uint32_t frf_r92_pad_hid_index=0xffffffffu;
/* R96 official Nintendo Switch Pro 057e:2009 USB command telemetry. */
volatile uint32_t frf_r96_switch_init_stage,frf_r96_switch_init_ack;
volatile uint32_t frf_r96_switch_init_errors,frf_r96_switch_input_rx;
volatile uint32_t frf_r96_switch_no_output_ep;
static uint8_t frf_r96_switch_input[64] __attribute__((aligned(64)));
static uint8_t frf_r96_switch_output[64] __attribute__((aligned(64)));
static void frf_r96_switch_command_init(uint32_t index)
{
    /* Reverse-engineered protocol 0x80 02 handshake, 03 baudrate,
       02 re-handshake, 04 force USB, then subcmd 03 report mode 30.
       Do not send 0x80 05: that reenables timeout/Bluetooth fallback. */
    static const uint8_t steps[3]={2u,3u,2u};
    for(uint32_t n=0u;n<3u;n++) {
        for(uint32_t j=0u;j<64u;j++)frf_r96_switch_output[j]=0u;
        frf_r96_switch_output[0]=0x80u;
        frf_r96_switch_output[1]=steps[n];
        frf_r96_switch_init_stage=1u+n;
        if(!frf_xhci_host_native_interrupt_out(index,
                                             frf_r96_switch_output,64u)) {
            ++frf_r96_switch_init_errors;
            /* Don't send 03 before first handshake; try Force USB below. */
            if(n==0u)break;
        }
        uint32_t got=0u;
        int ack=0;
        for(uint32_t t=0u;t<3u;t++) {
            if(!frf_xhci_host_native_interrupt_in_once(index,
                    frf_r96_switch_input,64u,&got))break;
            if(got>=2u && frf_r96_switch_input[0]==0x81u &&
               frf_r96_switch_input[1]==steps[n]) {
                ack=1;break;
            }
        }
        if(ack)frf_r96_switch_init_ack|=1u<<n;
        else ++frf_r96_switch_init_errors;
        if(n==0u && !ack)break;
    }
    for(uint32_t j=0u;j<64u;j++)frf_r96_switch_output[j]=0u;
    frf_r96_switch_output[0]=0x80u;
    frf_r96_switch_output[1]=0x04u; /* Force USB; no ACK */
    frf_r96_switch_init_stage=4u;
    if(!frf_xhci_host_native_interrupt_out(index,frf_r96_switch_output,64u))
        ++frf_r96_switch_init_errors;
    for(uint32_t j=0u;j<64u;j++)frf_r96_switch_output[j]=0u;
    frf_r96_switch_output[0]=0x01u; /* Rumble+subcommand */
    frf_r96_switch_output[2]=0x00u;
    frf_r96_switch_output[3]=0x01u;
    frf_r96_switch_output[4]=0x40u;
    frf_r96_switch_output[5]=0x40u;
    frf_r96_switch_output[6]=0x00u;
    frf_r96_switch_output[7]=0x01u;
    frf_r96_switch_output[8]=0x40u;
    frf_r96_switch_output[9]=0x40u;
    frf_r96_switch_output[10]=0x03u; /* SetInputReportMode */
    frf_r96_switch_output[11]=0x30u; /* full buttons/sticks */
    frf_r96_switch_init_stage=5u;
    if(!frf_xhci_host_native_interrupt_out(index,frf_r96_switch_output,64u))
        ++frf_r96_switch_init_errors;
    frf_r96_switch_init_stage=6u;
    kprintf("[R96-SWITCH] init slot%u ackMask=%02x txErrors=%u\n",
       index,frf_r96_switch_init_ack,frf_r96_switch_init_errors);
}

/* R58: independent host-side mouse trace; observed by CPU3 HDMI overlay.
 * Zero reports with zero polling means no mouse endpoint, not "no movement".
 * Polls/failures keep counting after HID endpoint becomes ready. */
volatile uint32_t frf_r58_hid_poll_attempts;
volatile uint32_t frf_r58_hid_poll_failures;
volatile uint32_t frf_r58_hid_short_reports;
volatile uint32_t frf_r58_hid_reports;
volatile uint32_t frf_r58_hid_movement;
volatile uint32_t frf_r58_hid_btn_changes;
volatile uint32_t frf_r58_hid_click_l,frf_r58_hid_click_r,frf_r58_hid_click_m;
volatile uint32_t frf_r58_hid_last_size,frf_r58_hid_raw;
volatile int32_t frf_r58_hid_dx,frf_r58_hid_dy;
volatile int32_t frf_r58_hid_sumx,frf_r58_hid_sumy;
volatile uint32_t frf_r58_hid_buttons,frf_r58_hid_ready;
extern void frf_xhci_host_diag_snapshot_cpu1(void);


#if defined(FRF_PI4_USB_MASS_RO)
extern void frf_pi4_um_init(void);
extern void frf_pi4_um_service(void);
extern uint32_t frf_pi4_um_capacity(void);
extern void frf_pi4_um_retry(uint64_t now,uint64_t hz);
#endif
static uint8_t pad_ready[8];
#include "frf_xinput.h"
int frf_r153c_pad_init(unsigned i,unsigned iface,int reconnect)
{
    if(i>=8u)return 0;
    pad_ready[i]=0u;
    frf_r92_pad_hid_index=i;
    ++frf_r91_pad_candidate;
    uint32_t vid=0u,pid=0u,report_len=0u,got_desc=0u;
    (void)frf_xhci_host_native_identity(i,&vid,&pid,&report_len);
    frf_native_usb_pad_set_identity_for(i,vid,pid);
    frf_r91_last_pad_vidpid=((vid&0xffffu)<<16)|(pid&0xffffu);
    frf_r91_pad_desc_expected=report_len;
    if(report_len==FRF_XINPUT_DESC) {
        static const uint8_t led[3]={1u,3u,6u};                 /* light 1 on: it blinks until told */
        pad_ready[i]=1u; ++frf_r91_pad_ready; frf_r91_pad_status=0x36u;
        (void)frf_native_usb_pad_enable_x360_for(i);
        (void)frf_xhci_host_native_interrupt_out(i,led,sizeof led);
        kprintf("[PAD] slot%u Xbox 360 pad %04x:%04x\n",i,vid,pid);
        return 1;
    }
    /* Pi3 USPi reads precisely wReportDescriptorLength from the
     * selected interface's HID descriptor, NOT a fixed 512B. */
    uint32_t wanted=report_len;
    if(wanted==0u)wanted=sizeof(frf_native_pad_descriptor);
    int desc_ok=0;
    if(wanted<=sizeof(frf_native_pad_descriptor)) {
        desc_ok=frf_xhci_host_native_control(i,0x81u,6u,0x2200u,
                             (uint16_t)iface,frf_native_pad_descriptor,
                             (uint16_t)wanted,1,&got_desc);
    }
    frf_r91_pad_desc_received=got_desc;
    frf_r91_pad_status=(desc_ok?0x10u:0xe1u);
    if(desc_ok && got_desc>=8u &&
       (!report_len || got_desc==report_len) &&
       frf_native_usb_pad_set_descriptor_for(i,
                             frf_native_pad_descriptor,got_desc)) {
        pad_ready[i]=1u;
        ++frf_r91_pad_ready;
        frf_r91_pad_status=0x05u;
        if(reconnect&&vid==0x057eu&&pid==0x2009u)frf_r96_switch_command_init(i);
    } else if(vid==0x057eu && pid==0x2009u &&
              frf_native_usb_pad_enable_switchpro_for(i)) {
        pad_ready[i]=1u;
        ++frf_r91_pad_ready;
        frf_r91_pad_status=0x96u;
        frf_r96_switch_command_init(i);
    } else if(vid==0x2563u && pid==0x0576u &&
              frf_native_usb_pad_enable_shanwan_for(i)) {
        /* Exact device-specific Pi3 layout: ID1=10B, ID5 mouse.
           Pi3 uses the fixed decoded layout instead of a generic
           parser. Keep the alternative only for that VID:PID. */
        pad_ready[i]=1u;
        ++frf_r91_pad_ready;
        frf_r91_pad_status=0x56u;
    } else if(desc_ok) {
        frf_r91_pad_status=0xe2u;
    }
    kprintf("[R91-PAD] slot%u VID:PID=%04x:%04x if%u reportDescriptor=%u received=%u ready=%u status=%02x\n",
           i,vid,pid,iface,report_len,got_desc,
           pad_ready[i]?1u:0u,frf_r91_pad_status);
    return pad_ready[i];
}
void frf_pi4_xhci_hid_main(void)
{
    while (!__atomic_load_n(&frf_usb_host_start_allowed, __ATOMIC_ACQUIRE))
        __asm__ volatile("wfe");
    extern void frf_boot_stage(unsigned stage);
    /* R130: CPU0's frf_usb_host_start_allowed is the ACTUAL
     * firmware/MMU/ROM handoff. By the time it publishes that flag,
     * early mailbox work is finished. R129 then waited an unrelated
     * fixed two seconds, keeping radio receivers unpolled during boot.
     * Start xHCI enumeration immediately after the real handoff.
     * The R125 bounded VL805 firmware/CNR and USB2 hub power-settle
     * requirements remain in the host/probe code and are NOT skipped. */
    frf_usb_prof_mark(U_START);
    frf_timebase_calibrate();
    frf_usb_prof_mark(U_CAL);
    frf_boot_stage(9);
    kprintf("[PI4-XHCI] CPU1 standalone HID start\n");
    /* R79: one bounded xHCI takeover per power cycle. The R76/R77 path
     * retried halt/HCRST/PCIe setup on every scan failure, risking corrupt
     * DMA state or contention with the guest. Failure is fail-closed:
     * CPU0 boot proceeds, CPU1 parks, no reboot and no repeat reset. */
    __atomic_store_n(&frf_usb_r54_attempts,1u,__ATOMIC_RELEASE);
    frf_sdlog_xhci_stage=1u;
    int scanned=frf_xhci_host_hid_scan_cpu1();
    frf_usb_prof_mark(U_SCAN);
    uint32_t count=scanned?frf_xhci_host_native_count():0u;
    unsigned keyboard=0u, mouse=0u, gamepad=0u;
    for(unsigned i=0;i<8u;i++)pad_ready[i]=0;
    for(unsigned j=0;j<8u;j++) {
        frf_pi4_hid_report_id[j]=0u;
        frf_pi4_hid_has_id[j]=0u;
        frf_pi4_mouse_report_mode[j]=0u;
        frf_pi4_mouse_3825_failed[j]=0u;
        frf_pi4_mouse_report_iface[j]=0u;
        frf_pi4_hid_vid[j]=frf_pi4_hid_pid[j]=0u;
    }

    if(count>8u)count=8u;
    for(uint32_t i=0u;i<count;i++) {
        uint32_t proto=255u,iface=0u;
        if(!frf_xhci_host_native_info(i,&proto,&iface))continue;
        if(proto==1u || proto==2u) {
            if(proto==1u)++keyboard;else ++mouse;
            uint32_t vid=0u,pid=0u,wanted=0u,received=0u;
            (void)frf_xhci_host_native_identity(i,&vid,&pid,&wanted);
            frf_pi4_hid_vid[i]=(uint16_t)vid;
            frf_pi4_hid_pid[i]=(uint16_t)pid;
            if(wanted>=8u && wanted<=sizeof(frf_pi4_hid_descriptor) &&
               frf_xhci_host_native_control(i,0x81u,6u,0x2200u,
                    (uint16_t)iface,frf_pi4_hid_descriptor,
                    (uint16_t)wanted,1,&received) && received==wanted) {
                uint8_t id=frf_pi4_find_report_id(frf_pi4_hid_descriptor,
                                                   received,proto);
                if(id) {
                    frf_pi4_hid_has_id[i]=1u;
                    frf_pi4_hid_report_id[i]=id;
                }
            }
            /* R146-M3825: all ordinary mice stay in proven boot mode,
             * including the original HP mouse. Exact 0000:3825 requires
             * REPORT protocol: its 6-byte ID1 + packed 12-bit X/Y +
             * signed wheel report cannot be represented by boot 3-byte.
             * Validate full descriptor and bit decoding before switching.
             * An invalid/truncated live report triggers fallback to boot. */
            if(proto==2u && received==wanted && wanted==66u &&
               frf_native_usb_mouse_3825_report_ready_for(i,vid,pid,
                    frf_pi4_hid_descriptor,received)) {
                if(frf_xhci_host_native_control(i,0x21u,0x0bu,1u,
                       (uint16_t)iface,NULL,0u,0,NULL)) {
                    frf_pi4_mouse_report_mode[i]=1u;
                    frf_pi4_mouse_report_iface[i]=(uint8_t)iface;
                    kprintf("[R146-3825] mouse slot%u: 6-byte ID1 report mode, packed X/Y + wheel ON\n",i);
                } else {
                    /* SET_PROTOCOL was rejected; boot pointer stays live.
                     * The 3825 boot packet has no report ID. */
                    frf_pi4_hid_has_id[i]=0u;
                    kprintf("[R146-3825] slot%u report switch failed, boot pointer retained\n",i);
                }
            }
#if defined(FRF_PI4_MOUSE_REPORT_PROTOCOL_EXPERIMENTAL)
            else if(proto==2u && received==wanted &&
               frf_native_usb_mouse_set_descriptor_for(i,
                    frf_pi4_hid_descriptor,received) &&
               frf_xhci_host_native_control(i,0x21u,0x0bu,1u,
                    (uint16_t)iface,NULL,0u,0,NULL)) {
                frf_pi4_mouse_report_mode[i]=1u;
                frf_pi4_mouse_report_iface[i]=(uint8_t)iface;
                kprintf("[R144-WHEEL] experimental mouse slot%u report protocol enabled\n",i);
            }
#endif
            else if(proto==2u)
                kprintf("[R145-MOUSE] slot%u stays in proven boot protocol\n",i);
            kprintf("[PI4-HID] slot%u VID:PID=%04x:%04x proto%u descriptor=%u reportID=%u\n",
                    i,vid,pid,proto,received,frf_pi4_hid_report_id[i]);
        }
        else if(proto==0u) {
            if(frf_r153c_pad_init(i,iface,0))++gamepad;
        }
    }
    frf_usb_prof_mark(U_HID);
#if defined(FRF_PI4_USB_MASS_RO)
    frf_pi4_um_init();
#endif
    frf_usb_prof_mark(U_MSC);
#if defined(FRF_PI4_USB_MASS_RO)
    kprintf("[R112-USB] HID interfaces=%u keyboard=%u mouse=%u gamepad=%u storage=%u\n",
            count,keyboard,mouse,gamepad,frf_pi4_um_capacity()?1u:0u);
#else
    kprintf("[R112-USB] HID interfaces=%u keyboard=%u mouse=%u gamepad=%u (no MSC build)\n",
            count,keyboard,mouse,gamepad);
#endif
    frf_xhci_host_diag_snapshot_cpu1();
    __atomic_store_n(&frf_r58_hid_ready,(keyboard+mouse+gamepad)?1u:0u,__ATOMIC_RELEASE);
    __atomic_store_n(&frf_usb_mouse_present,mouse?1u:0u,__ATOMIC_RELEASE);
#if defined(FRF_PI4_USB_MASS_RO)
    frf_post_usb_devices(keyboard,mouse,gamepad,frf_pi4_um_capacity()?1u:0u);
#else
    frf_post_usb_devices(keyboard,mouse,gamepad,0u);
#endif
#if defined(FRF_BOOT_POST) && defined(FRF_VIRTUAL_AGA)
    extern uint64_t frf_boot_ticks[9];
    uint64_t stamp;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(stamp));
    __atomic_store_n(&frf_boot_ticks[6],stamp,__ATOMIC_RELEASE);
#endif
    frf_usb_prof_mark(U_READY);
    __atomic_store_n(&frf_usb_boot_ready,1u,__ATOMIC_RELEASE);
    __asm__ volatile("dmb ish; sev" ::: "memory");
#if defined(FRF_PI4_USB_MASS_RO)
    if((!count || !(keyboard+mouse+gamepad)) && !frf_xhci_host_msc_slot()) {
#else
    if(!count || !(keyboard+mouse+gamepad)) {
#endif
        frf_sdlog_xhci_stage=0x80000080u;
        frf_post_usb_devices(0u,0u,0u,0u);
        kprintf("[R114-USB] no supported native HID endpoint; POST failed stage, park CPU1\n");
        for (;;) {                                              /* no USB input: drives, sound and Bluetooth go on */
            frf_usb_let_go();
#if defined(FRF_PI4_USB_MASS_RO)
            frf_pi4_um_service();
#endif
#ifdef FRF_PI4_BT
            frf_bt_poll();
#endif
            frf_core1_service();
            __asm__ volatile("yield");
        }
    }
    frf_sdlog_xhci_stage=60u;
    frf_boot_stage(10);
    kprintf("[R80-USB] ARM USB: keyboard=%u mouse=%u gamepad=%u slots=%u\n",
            keyboard,mouse,gamepad,count);

    /* Poll all endpoints concurrently. Each live device has one outstanding
     * xHCI IN TD; CPU1 never blocks on an idle keyboard while a mouse is
     * generating movement. Completion events are matched by TRB pointer. */
    uint8_t report[64] __attribute__((aligned(64)));
    unsigned prev_buttons=0u;
    uint64_t log_next=0u,log_now=0u,log_hz=frf_timebase_hz();
    if(log_hz<1000000u || log_hz>1000000000u)log_hz=54000000u;
    __asm__ volatile("mrs %0, cntpct_el0":"=r"(log_now));
    log_next=log_now+log_hz*5u;
    for(;;) {
        frf_usb_let_go();
#ifdef FRF_PI4_BT
        frf_bt_poll();
#endif
        frf_core1_service();                                    /* the HDMI sound, while core 2 has the PowerPC */
#if defined(FRF_PI4_USB_MASS_RO)
        frf_pi4_um_service();
        frf_pi4_um_retry(log_now,log_hz);
        { extern void frf_pi4_um_flush(void),frf_files_service(void); frf_pi4_um_flush(); frf_files_service(); }
#endif
        /* The Pi3 host reboot uses aga_reboot(0); here this path is
           CPU1-only and works whether the guest is in AGS, Workbench
           or a WHDLoad game.  No 68k keyboard reset injection. */
        if(__atomic_exchange_n(&frf_native_usb_arm_reset_pending,0u,
                               __ATOMIC_ACQ_REL)) {
            extern void aga_reboot(int tryboot);
            kprintf("[R93-USB] LShift+Ctrl+F11: ARM full reboot requested\n");
            frf_sdlog_xhci_stage=0x9300f11u;
            aga_reboot(0);
            __builtin_unreachable();
        }
        if(__atomic_exchange_n(&frf_native_usb_pad_resync_pending,0u,__ATOMIC_ACQ_REL))
            frf_xhci_host_pad_resync();
        uint32_t got=0u,device=0u,proto=255u;
        __atomic_add_fetch(&frf_r58_hid_poll_attempts,1u,__ATOMIC_RELAXED);
        int completed=frf_xhci_host_native_poll_any(report,sizeof(report),
                                                     &got,&device,&proto);
        if(completed && device<count) {
            /* HID Report Protocol may prepend a report ID to boot-format
             * keyboard/mouse payloads; strip only the descriptor-declared ID.
             * Do not reinterpret unrelated reports from a combo receiver. */
            /* R144 report-mode mice are decoded directly from their HID
             * descriptor, including report ID; do not strip/guess first. */
            if(proto==2u && frf_pi4_mouse_report_mode[device]) {
                uint8_t normal[4];
                if(frf_native_usb_mouse_decode_for(device,report,got,normal)){
                    frf_pi4_mouse_3825_failed[device]=0u;
                    ++frf_pi4_mouse_3825_good;
                    for(unsigned j=0;j<4u;j++)report[j]=normal[j];
                    got=4u;
                } else {
                    ++frf_pi4_mouse_3825_bad;
                    /* R146-M3825: never misinterpret six-byte packed report
                     * as boot X/Y. Two rejected reports indicate device
                     * rejected report-mode, changed descriptor or switched
                     * format. Switch just that mouse back to boot mode.
                     * Attempt control only after its IN TD completed. */
                    if(frf_pi4_mouse_3825_failed[device]<3u)
                        ++frf_pi4_mouse_3825_failed[device];
                    if(frf_pi4_mouse_3825_failed[device]>=2u &&
                       frf_xhci_host_native_control(device,0x21u,0x0bu,0u,
                             frf_pi4_mouse_report_iface[device],NULL,0u,0,NULL)) {
                        frf_pi4_mouse_report_mode[device]=0u;
                        frf_pi4_hid_has_id[device]=0u;
                        ++frf_pi4_mouse_3825_fallbacks;
                        kprintf("[R146-3825] slot%u invalid reports: restored boot mouse\n",device);
                    }
                    continue;
                }
            } else if(frf_pi4_hid_has_id[device] && (proto==1u || proto==2u)) {
                uint32_t id=frf_pi4_hid_report_id[device];
                /* Pi3-v1.121 compatibility: boot protocol omits report IDs.
                 * Some wireless receivers ignore SET_PROTOCOL and keep IDs.
                 * A 4B mouse report is ID + buttons + dx + dy (not >=5B).
                 * Other IDs on a composite interface are not mouse input. */
                if(got && report[0]==id &&
                   ((proto==1u && got>=9u) ||
                    (proto==2u && got>=4u))) {
                    for(uint32_t j=1u;j<got;j++)report[j-1u]=report[j];
                    --got;
                } else if(!((proto==1u && got==8u) ||
                            (proto==2u && got>=3u && got<=4u &&
                             (report[0]&0xf8u)==0u))) {
                    continue;
                }
            }
            __atomic_store_n(&frf_r58_hid_last_size,got,__ATOMIC_RELAXED);
            if(proto==1u && frf_r23_keyboard_allowed(
                       frf_pi4_hid_vid[device],frf_pi4_hid_pid[device],
                       proto,got)) {
                frf_native_usb_keyboard_report(report);
                frf_sdlog_xhci_stage=71u;
            } else if(proto==0u && pad_ready[device] && got>0u) {
                uint32_t word=0u;
                for(uint32_t j=0u;j<got && j<4u;j++)
                    word|=(uint32_t)report[j]<<(8u*j);
                __atomic_store_n(&frf_r127_legacy_report_word,word,__ATOMIC_RELEASE);
                __atomic_add_fetch(&frf_r127_legacy_report_rx,1u,__ATOMIC_RELAXED);
                if(report[0]==0x30u || report[0]==0x21u ||
                   report[0]==0x3fu)
                    ++frf_r96_switch_input_rx;
                frf_r91_last_pad_report=report[0];
                frf_r91_last_pad_report_bytes=got;
                if(frf_native_usb_pad_report_for(device,report,got)) {
                    ++frf_r91_pad_accepted;
                    extern volatile uint32_t frf_r154a_resync_status;
                    if(__atomic_load_n(&frf_r154a_resync_status,__ATOMIC_ACQUIRE)==3)
                        __atomic_store_n(&frf_r154a_resync_status,5,__ATOMIC_RELEASE);
                    frf_sdlog_xhci_stage=72u;
                }
            } else if(proto==2u && got>=3u) {
                frf_native_usb_mouse_report(report,got);
                unsigned buttons=report[0]&7u;
                int dx=(int)(int8_t)report[1];
                int dy=(int)(int8_t)report[2];
                uint32_t raw=(uint32_t)report[0]|((uint32_t)report[1]<<8)|
                       ((uint32_t)report[2]<<16)|
                       ((uint32_t)(got>=4u?report[3]:0u)<<24);
                __atomic_store_n(&frf_r58_hid_raw,raw,__ATOMIC_RELEASE);
                __atomic_store_n(&frf_r58_hid_dx,dx,__ATOMIC_RELAXED);
                __atomic_store_n(&frf_r58_hid_dy,dy,__ATOMIC_RELAXED);
                __atomic_store_n(&frf_r58_hid_buttons,buttons,__ATOMIC_RELAXED);
                __atomic_add_fetch(&frf_r58_hid_reports,1u,__ATOMIC_RELAXED);
                if(dx || dy) {
                    __atomic_add_fetch(&frf_r58_hid_movement,1u,__ATOMIC_RELAXED);
                    __atomic_add_fetch(&frf_r58_hid_sumx,dx,__ATOMIC_RELAXED);
                    __atomic_add_fetch(&frf_r58_hid_sumy,dy,__ATOMIC_RELAXED);
                }
                if((buttons^prev_buttons)&7u) {
                    __atomic_add_fetch(&frf_r58_hid_btn_changes,1u,__ATOMIC_RELAXED);
                    if((buttons&1u) && !(prev_buttons&1u))
                        __atomic_add_fetch(&frf_r58_hid_click_l,1u,__ATOMIC_RELAXED);
                    if((buttons&2u) && !(prev_buttons&2u))
                        __atomic_add_fetch(&frf_r58_hid_click_r,1u,__ATOMIC_RELAXED);
                    if((buttons&4u) && !(prev_buttons&4u))
                        __atomic_add_fetch(&frf_r58_hid_click_m,1u,__ATOMIC_RELAXED);
                }
                prev_buttons=buttons;
                __atomic_store_n(&frf_usb_mouse_buttons,
                                 (uint8_t)buttons,__ATOMIC_RELEASE);
                __atomic_store_n(&frf_usb_mouse_seen,1u,__ATOMIC_RELEASE);
                frf_sdlog_xhci_stage=70u;
            } else {
                __atomic_add_fetch(&frf_r58_hid_short_reports,1u,__ATOMIC_RELAXED);
            }
        }
        __asm__ volatile("mrs %0, cntpct_el0":"=r"(log_now));
        if(log_now>=log_next) {
            extern volatile uint32_t frf_r82_completed[4],frf_r82_failed[4];
            extern volatile uint32_t frf_r83_last_slot,frf_r83_last_ep,frf_r83_last_cc;
            kprintf("[R83-USB] K=%u M=%u G=%u polls=%u reports=%u/%u/%u TD=%u/%u/%u/%u bad=%u/%u/%u/%u lastSlot=%u EP=%u CC=%u\n",
                keyboard,mouse,gamepad,frf_r58_hid_poll_attempts,
                frf_native_usb_key_reports,frf_native_usb_mouse_reports,frf_native_usb_pad_reports,
                frf_r82_completed[0],frf_r82_completed[1],frf_r82_completed[2],frf_r82_completed[3],
                frf_r82_failed[0],frf_r82_failed[1],frf_r82_failed[2],frf_r82_failed[3],
                frf_r83_last_slot,frf_r83_last_ep,frf_r83_last_cc);
            extern volatile uint32_t frf_r153b_pad_kicks,frf_r153b_pad_ep_faults,
                frf_r153b_pad_wake_reports,frf_r153b_pad_port_resumes,
                frf_r153b_pad_port_disabled,frf_r153b_pad_last_ep_state,
                frf_r153b_pad_reenum_retry;
            if(gamepad)kprintf("[R153B-PAD] kicks=%u epFault=%u wakeRx=%u resume=%u disabled=%u epState=%u slowRetry=%u\n",
                frf_r153b_pad_kicks,frf_r153b_pad_ep_faults,frf_r153b_pad_wake_reports,
                frf_r153b_pad_port_resumes,frf_r153b_pad_port_disabled,
                frf_r153b_pad_last_ep_state,frf_r153b_pad_reenum_retry);
            log_next=log_now+log_hz*5u;
        }
        for (unsigned i=0;i<16;i++) __asm__ volatile("yield");
    }
}
