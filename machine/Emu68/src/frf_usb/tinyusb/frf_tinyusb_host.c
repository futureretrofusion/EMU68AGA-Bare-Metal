/* SPDX-License-Identifier: GPL-2.0-only
 * EMU68AGA TinyUSB host glue. The vendored TinyUSB sources are MIT.
 * Experimental: DWC2 hardware and TT split scheduling need a Pi3 test.
 *
 * TinyUSB host task and DWC2 interrupt pump both live exclusively on CPU1.
 * ARM is big-endian but DWC2 register and FIFO words are little-endian.
 * Only DWC2 register types use LE scalar storage; the normal host stack
 * remains BE. This version uses BCM2837 GPU-addressed internal DMA.
 */
#include <stdint.h>
#include <stddef.h>
#include "tusb.h"
#include "frf_usb_lend_shim.h"
#include "../frf_usb_mass.h"
#include "../frf_pi4_mouse_bridge.h"
#include "../frf_r22_input_diag.h"
#include "frf_r23_keyboard_guard.h"
#include "../neptune/frf_neptune_config.h"

#include "host/hcd.h"
#include "class/hid/hid_host.h"
#include "class/msc/msc_host.h"
#include "common/tusb_fifo.h"

extern volatile uint8_t frf_usb_boot_ready;
extern volatile uint8_t frf_usb_mouse_present;
extern volatile uint8_t frf_usb_mouse_seen;
extern volatile uint8_t frf_usb_mouse_buttons;
extern void frf_native_usb_keyboard_boot_report(const uint8_t report[8]);
extern void frf_native_usb_keyboard_force_release(void);
extern uint8_t frf_native_usb_keyboard_led_mask(void);
extern void frf_native_usb_keyboard_stats(uint32_t out[5]);
extern void frf_vcia_keyboard_stats(uint32_t*,uint32_t*,uint32_t*,
                                    uint32_t*,uint32_t*);

extern int frf_native_usb_reboot_requested(void);
extern void aga_reboot(int tryboot);
extern void aga_virtual_mouse_update(int dx,int dy,unsigned buttons);
extern void frf_boot_stage(unsigned stage);
extern void frf_post_native_usb_stage(unsigned stage,int rc,
                                     uint32_t detail,uint32_t aux);
extern void frf_post_native_usb_ahb(unsigned raw);
extern void frf_post_native_usb_peripherals(uint32_t,uint32_t,uint32_t);
extern void frf_post_native_usb_vendor_probe(uint32_t,uint32_t,uint32_t);
extern void kprintf(const char *format,...);
extern void frf_tinyusb_msc_mount(uint8_t addr);
extern void frf_tinyusb_msc_unmount(uint8_t addr);
extern void frf_tinyusb_msc_service(void);
extern uint32_t frf_tinyusb_msc_devices(void);
extern uint32_t frf_tinyusb_msc_capacity(void);
extern uint32_t frf_tinyusb_msc_capacity(void);
extern void frf_tinyusb_pad_mount(uint8_t,uint8_t,const uint8_t*,uint16_t);
extern void frf_tinyusb_pad_unmount(uint8_t,uint8_t);
extern void frf_tinyusb_pad_report(uint8_t,uint8_t,const uint8_t*,uint16_t);
extern uint32_t frf_tinyusb_gamepad_count(void);
extern uint32_t frf_tinyusb_gamepad_reports(void);
extern int frf_pad_is_dyonder(uint16_t,uint16_t);
extern uint32_t frf_tinyusb_dyonder_reports(void);
extern uint32_t frf_tinyusb_dyonder_ignored(void);
extern void frf_tinyusb_pad_retry_task(void);
extern int frf_tinyusb_pad_is_dyonder_interface(uint8_t,uint8_t);
extern int frf_r19_hid_mapped_interface(uint8_t,uint8_t);
extern int frf_r20_compat_receive(uint8_t,uint8_t,const uint8_t*,uint16_t);
extern int frf_r27_receive(uint8_t,uint8_t,const uint8_t*,uint16_t);
extern uint32_t frf_r27_seen(void),frf_r27_ok(void),frf_r27_bad(void),frf_r27_joy(void),frf_r27_fire(void);
extern uint32_t frf_r20_seen(void),frf_r20_valid(void);
extern uint32_t frf_r20_rejected(void),frf_r20_joy(void);
extern uint32_t frf_r20_fire(void),frf_r20_dev(void);
extern void frf_post_r20_compat(const uint32_t fields[6]);
extern void frf_post_r26_get_stats(uint32_t,uint32_t,uint32_t,uint32_t);
extern void frf_post_native_usb_device_event(uint32_t,uint32_t,uint32_t,uint32_t);
extern void frf_post_native_usb_input_trace(const uint32_t *fields,unsigned count);
extern void aga_virtual_joy_link_stats(uint32_t out[4]);
extern uint32_t frf_tinyusb_xpad_raw_reports(void);
extern uint32_t frf_tinyusb_xpad_raw_data0(void);
extern uint32_t frf_tinyusb_xpad_raw_data1(void);
extern uint32_t frf_tinyusb_xpad_raw_meta(void);
extern void frf_tinyusb_vendor_probe_snapshot(uint32_t out[7]);
extern void frf_post_native_usb_probe_trace(const uint32_t fields[7]);
extern void frf_usb_packet_capture(uint8_t,uint8_t,uint8_t,const uint8_t*,uint16_t);
extern void frf_usb_packet_capture_snapshot(uint32_t out[55]);
extern void frf_post_native_usb_packet_bytes(const uint32_t words[55]);
extern void frf_post_r19_hid_map(const uint32_t fields[6]);
extern uint32_t frf_r19_hid_packet_count(void);
extern uint32_t frf_r19_hid_valid_count(void);
extern uint32_t frf_r19_hid_last_joy(void);
extern uint32_t frf_r19_hid_last_fire(void);
extern uint32_t frf_r19_hid_last_address(void);
extern uint32_t frf_r19_hid_field_count(void);


extern void frf_post_native_usb_pad_stats(uint32_t,uint32_t);
extern void frf_tinyusb_xpad_task(void);
extern void frf_ua700_stats(uint32_t out[5]);
extern void frf_ua700_guest_service(void);
extern uint32_t frf_tinyusb_xpad_count(void);
extern uint32_t frf_tinyusb_xpad_packets(void);
extern uint32_t frf_hid_xfer_error_count(void);

/* Pi3 GPU/DWC2 DMA sees CPU RAM through the 0xC0000000 bus alias.
   Translate every virtual pointer through Emu68's live stage-1 MMU tables.
   DMA is attempted only for the Pi3 USB controller, never copied USPi code. */
extern uintptr_t mmu_virt2phys(uintptr_t va);
static volatile uint32_t frf_usb_dma_invalid_address;
void* tusb_app_virt_to_phys(void *virtual_address)
{
    if (!virtual_address) return NULL;
    uintptr_t physical=mmu_virt2phys((uintptr_t)virtual_address);
    if (physical == (uintptr_t)-1 || physical >= 0x40000000u) {
        frf_usb_dma_invalid_address++;
        return NULL;
    }
    return (void *)(uintptr_t)((physical & 0x3fffffffu) | 0xc0000000u);
}
static volatile uint32_t frf_usb_hid_keyboard,frf_usb_hid_mouse,frf_usb_storage;
static volatile uint32_t frf_usb_hid_interfaces;
static uint32_t post_hub_seen,post_last_vidpid;
static uint32_t post_hub_addresses;
// One-shot diagnostic from hub.c generic power-good scan: same encoding as
// the 14 Dec Pi3B+ LAN7515 RC4 test (port[31:24], status[23:8], change[7:0]).
static volatile uint32_t frf_hub_scan_last;
/* RC17: each hub (17..20) retains an 8-port snapshot:
 * bits 24..31 USB hub address; 16..23 scan-failure port bitmap;
 * 8..15 powered port bitmap; 0..7 connected port bitmap.
 * This is a *snapshot* of power-good scan, not a connection-change log.
 * The last port alone (RC16) cannot diagnose a multiport external hub. */
static volatile uint32_t frf_hub_ports[4];
static volatile uint32_t frf_rc17_switch_iface,frf_rc17_switch_bind;
static volatile uint32_t frf_rc17_last_unbound,frf_rc17_msc_iface;
static volatile uint32_t frf_rc17_ifaces_scanned;
void frf_rc17_interface_trace(uint8_t addr,uint16_t vid,uint16_t pid,
    uint8_t itf,uint8_t cls,uint8_t sub,uint8_t proto,uint8_t bound,uint8_t drv)
{
    const uint32_t iface=((uint32_t)addr<<24)|
                         ((uint32_t)itf<<16)|((uint32_t)cls<<8)|proto;
    ++frf_rc17_ifaces_scanned;
    if(vid==0x057eu && pid==0x2009u){
        frf_rc17_switch_iface=iface;
        frf_rc17_switch_bind=((uint32_t)sub<<24)|
                             ((uint32_t)drv<<16)|
                             (bound?0x00000002u:0x00000003u);
    }
    if(cls==8u)frf_rc17_msc_iface=iface;
    if(!bound)frf_rc17_last_unbound=iface;
}
void frf_pi3_hub_scan_trace(uint8_t addr,uint8_t port,uint16_t status,uint16_t change)
{
    __atomic_store_n(&frf_hub_scan_last,
        ((uint32_t)port<<24)|((uint32_t)status<<8)|(change&0xffu),__ATOMIC_RELAXED);
    if(addr>16u && addr<=20u && port>=1u && port<=8u){
        const unsigned slot=(unsigned)addr-17u,bit=(unsigned)port-1u;
        uint32_t v=frf_hub_ports[slot],mask=1u<<bit;
        v=(v&0x00ffffffu)|((uint32_t)addr<<24);
        if(status==0xfffeu)v|=mask<<16;
        else{
            v&=~(mask<<16);
            if(status&0x0100u)v|=mask<<8;else v&=~(mask<<8);
            if(status&0x0001u)v|=mask;else v&=~mask;
        }
        frf_hub_ports[slot]=v;
    }
    kprintf("[PI3-HUB] addr=%u port=%u status=%04x change=%04x\n",
            addr,port,status,change);
}
uint32_t frf_pi3_hub_scan_state(void)
{
    return __atomic_load_n(&frf_hub_scan_last,__ATOMIC_RELAXED);
}
static uint32_t nep_cfg_ok,nep_cfg_bad;
void frf_tinyusb_neptune_stats(uint32_t *ok,uint32_t *bad)
{
    *ok=__atomic_load_n(&nep_cfg_ok,__ATOMIC_RELAXED);
    *bad=__atomic_load_n(&nep_cfg_bad,__ATOMIC_RELAXED);
}
int frf_tinyusb_neptune_header(const uint8_t *b,uint32_t received,uint32_t capacity,uint16_t *total)
{
    int rc=frf_nep_config_header(b,received,capacity,total);
    if(rc)__atomic_add_fetch(&nep_cfg_bad,1,__ATOMIC_RELAXED);
    return rc==FRF_NEP_DESC_OK;
}
int frf_tinyusb_neptune_validate(uint8_t addr,const uint8_t *b,uint32_t received,uint32_t capacity)
{
    frf_nep_config_summary s;
    int rc=frf_nep_config_scan(b,received,capacity,&s);
    if(rc){
        __atomic_add_fetch(&nep_cfg_bad,1,__ATOMIC_RELAXED);
        kprintf("[NEP] addr=%u descriptor rejected rc=%d received=%u\n",addr,rc,received);
        return 0;
    }
    __atomic_add_fetch(&nep_cfg_ok,1,__ATOMIC_RELAXED);
    kprintf("[NEP] addr=%u cfg=%u bytes=%u itf=%u alt=%u ep=%u HID=%u MSC=%u AUD=%u HUB=%u VEN=%u\n",
       addr,s.value,s.total,s.interfaces,s.alternate,s.endpoints,s.hid,s.msc,s.audio,s.hub,s.vendor);
    return 1;
}

void tuh_enum_descriptor_device_cb(uint8_t addr,const tusb_desc_device_t *d)
{
    const uint8_t *b=(const uint8_t*)d;
    if(!b || b[0]!=18u || b[1]!=1u)return;
    post_last_vidpid=((uint32_t)b[8]<<16)|((uint32_t)b[9]<<24)|b[10]|((uint32_t)b[11]<<8);
    if(b[4]==9u && addr<32u && !(post_hub_addresses&(1u<<addr))){
        post_hub_addresses|=1u<<addr;++post_hub_seen;
    }
}
extern int frf_post_pi3_active(void);
extern void frf_post_pi3_summary(const uint32_t*);
static void frf_post_pi3_live(uint32_t port);
static volatile uint32_t frf_r40a_hid_desc_length;
uint32_t frf_r40a_hid_desc_len(void){return frf_r40a_hid_desc_length;}
static volatile uint32_t frf_enum_failed_xfers; /* tracked from USB enumeration callbacks */
uint32_t tusb_time_millis_api(void);
/* R38: Every HID interrupt-IN endpoint must be polled even if we have not
   identified it as a gamepad. The old retry task only visited claimed pads,
   so an early missed transfer could leave PAD=0 until an unrelated button
   event. Callback resubmission is still preferred; this only repairs idle
   interfaces and never submits an endpoint that is busy. */
/* RC20: RC19 boot handling remains unchanged for all unknown mice.
 * The exact Pi4 R146 3825 device may try report mode once after its
 * first successful boot packet, outside enumeration and IN transfer.
 * Failed report mode falls back to boot and is not retried until mount. */
struct frf_mouse_bridge {
    struct R144MouseLayout layout;
    uint8_t eligible,passive,tried,pending,mode,bad;
};
static struct frf_mouse_bridge mouse_bridge[17][CFG_TUH_HID];
static struct frf_mouse_bridge *mouse_state(uint8_t a,uint8_t i)
{ return a && a<=16u && i<CFG_TUH_HID ? &mouse_bridge[a][i] : 0; }
static volatile uint32_t mouse_wheel_reports,mouse_wheel_notches,mouse_last_len,mouse_mode,mouse_vidpid,mouse_eligible;
extern int frf_vcia_wheel_pair(uint8_t code);
static void mouse_wheel(int delta)
{
    if(!delta)return;
    __atomic_add_fetch(&mouse_wheel_reports,1,__ATOMIC_RELAXED);
    unsigned n=(unsigned)(delta<0?-delta:delta);
    if(n>8)n=8;
    while(n-- && frf_vcia_wheel_pair(frf_wheel_key(delta)))
        __atomic_add_fetch(&mouse_wheel_notches,1,__ATOMIC_RELAXED);
}
void frf_tinyusb_mouse_wheel_stats(uint32_t *reports,uint32_t *notches)
{
    if(reports)*reports=__atomic_load_n(&mouse_wheel_reports,__ATOMIC_RELAXED);
    if(notches)*notches=__atomic_load_n(&mouse_wheel_notches,__ATOMIC_RELAXED);
}
void frf_tinyusb_mouse_packet_stats(uint32_t *len,uint32_t *mode)
{
    *len=__atomic_load_n(&mouse_last_len,__ATOMIC_RELAXED);
    *mode=__atomic_load_n(&mouse_mode,__ATOMIC_RELAXED);
}
volatile uint32_t frf_mouse_clicks[2];           /* left and right presses that arrived, for the menu */
void frf_tinyusb_mouse_identity_stats(uint32_t *id,uint32_t *eligible)
{
    *id=__atomic_load_n(&mouse_vidpid,__ATOMIC_RELAXED);
    *eligible=__atomic_load_n(&mouse_eligible,__ATOMIC_RELAXED);
}
#define FRF_HID_WATCH_SLOTS 16u
static struct {
    uint8_t addr,idx;
    uint8_t errors;                         /* in a row */
    uint32_t due_ms;
} frf_hid_watch[FRF_HID_WATCH_SLOTS];
static volatile uint32_t frf_hid_retry_attempts,frf_hid_retry_ok,frf_hid_retry_failed;
static void frf_hid_watch_mount(uint8_t addr,uint8_t idx) {
    if(!addr)return;
    for(unsigned i=0;i<FRF_HID_WATCH_SLOTS;i++)
        if(frf_hid_watch[i].addr==addr && frf_hid_watch[i].idx==idx)return;
    for(unsigned i=0;i<FRF_HID_WATCH_SLOTS;i++) {
        if(frf_hid_watch[i].addr)continue;
        frf_hid_watch[i].addr=addr;
        frf_hid_watch[i].idx=idx;
        frf_hid_watch[i].errors=0u;
        frf_hid_watch[i].due_ms=tusb_time_millis_api()+30u;
        return;
    }
}
static void frf_hid_watch_unmount(uint8_t addr,uint8_t idx) {
    for(unsigned i=0;i<FRF_HID_WATCH_SLOTS;i++){
        if(frf_hid_watch[i].addr==addr && frf_hid_watch[i].idx==idx)
            frf_hid_watch[i].addr=0u;
    }
}
/* RC55: an interface that keeps failing is asked less and less often, down to
 * twice a second, so that it does not take the hub's time from the others. It
 * is never given up, and its first good report puts it back to normal. */
void frf_hid_in_result(uint8_t addr,uint8_t idx,int ok) {
    for(unsigned i=0;i<FRF_HID_WATCH_SLOTS;i++) {
        if(!addr || frf_hid_watch[i].addr!=addr || frf_hid_watch[i].idx!=idx)continue;
        if(ok){ frf_hid_watch[i].errors=0u; return; }
        const uint32_t wait=frf_hid_watch[i].errors<5u?25u<<frf_hid_watch[i].errors:500u;
        if(frf_hid_watch[i].errors<5u)++frf_hid_watch[i].errors;
        frf_hid_watch[i].due_ms=tusb_time_millis_api()+wait;
        return;
    }
}
static void frf_hid_watch_retry(void) {
    const uint32_t now=tusb_time_millis_api();
    for(unsigned i=0;i<FRF_HID_WATCH_SLOTS;i++) {
        uint8_t addr=frf_hid_watch[i].addr;
        const uint8_t idx=frf_hid_watch[i].idx;
        if(!addr || (int32_t)(now-frf_hid_watch[i].due_ms)<0)continue;
        frf_hid_watch[i].due_ms=now+25u;
        struct frf_mouse_bridge *m=mouse_state(addr,idx);
        if(m && m->pending)continue;
        if(!tuh_hid_receive_ready(addr,idx))continue;
        ++frf_hid_retry_attempts;
        if(tuh_hid_receive_report(addr,idx))++frf_hid_retry_ok;
        else ++frf_hid_retry_failed;
    }
}

#ifdef FRF_USB_DIAG_HOLD
static uint32_t frf_usb_diag_last_irq,frf_usb_diag_chan_irq,frf_usb_diag_port_irq;
extern void frf_post_native_usb_trace(const uint32_t*,unsigned);
#endif
static volatile uint32_t frf_usb_reports,frf_usb_enumerations;
static volatile uint32_t frf_r23_keyboard_report_ok,frf_r23_gamepad_kbd_blocked;
static volatile uint32_t frf_r23_malformed_kbd,frf_r23_keyboard_last;
static volatile uint32_t frf_r23_keyboard_last_mount;
/* USB HID output report with a persistent DMA-safe buffer. Queue the Caps
 * LED change from the keyboard callback; submit on CPU1 outside the HID IN
 * callback. Keyboard without LED report gets 3 tries only, never blocks input.
 * HID bit 1 = Caps Lock, mirrors the virtual Amiga's mechanical latch. */
#define FRF_KBDS 8u
static struct frf_kbd {
    uint8_t addr,idx,desired,wire,done,busy,pending,tries;
    uint32_t last_ms;
    uint8_t last[8],report_id;
} frf_kbd[FRF_KBDS];
static struct frf_kbd *kbd_find(uint8_t addr,uint8_t idx)
{
    for(unsigned i=0;i<FRF_KBDS;i++)if(frf_kbd[i].addr==addr && (!addr || frf_kbd[i].idx==idx))return &frf_kbd[i];
    return 0;
}
/* All keyboards act as one: a key is down while any of them holds it. */
static void kbd_merge(void)
{
    uint8_t r[8]={0}; unsigned n=2;
    for(unsigned i=0;i<FRF_KBDS;i++)if(frf_kbd[i].addr){
        r[0]|=frf_kbd[i].last[0];
        for(unsigned k=2;k<8u;k++){
            const uint8_t u=frf_kbd[i].last[k]; unsigned q=2;
            if(u<4u)continue;
            while(q<n && r[q]!=u)q++;
            if(q==n && n<8u)r[n++]=u;
        }
    }
    frf_native_usb_keyboard_boot_report(r);
}
static void kbd_report(uint8_t addr,uint8_t idx,const uint8_t *data)
{
    struct frf_kbd *k=kbd_find(addr,idx);
    if(!k)return;
    for(unsigned i=2;i<8u;i++)if(data[i]>=1u && data[i]<=3u)return;   /* rollover error: not "all keys up" */
    for(unsigned i=0;i<8u;i++)k->last[i]=data[i];
    kbd_merge();
}
static void kbd_led_update(void)
{
    const uint8_t leds=frf_native_usb_keyboard_led_mask();
    for(unsigned i=0;i<FRF_KBDS;i++)if(frf_kbd[i].addr && frf_kbd[i].desired!=leds){
        frf_kbd[i].desired=leds; frf_kbd[i].pending=1; frf_kbd[i].tries=0;
    }
}
void tuh_hid_set_report_complete_cb(uint8_t addr,uint8_t idx,
                                     uint8_t report_id,uint8_t type,uint16_t len)
{
    (void)report_id;
    struct frf_kbd *k=kbd_find(addr,idx);
    if(!addr || !k || type!=HID_REPORT_TYPE_OUTPUT || !k->busy)return;
    k->busy=0;
    if(len==1u){
        k->done=k->wire;
        k->tries=0;
        k->pending=(k->done!=k->desired);
    }else k->pending=k->tries<3u;  /* unsupported: do not hammer USB control EP */
}
static void frf_kbd_led_service(void)
{
    const uint32_t now=tusb_time_millis_api();
    for(unsigned i=0;i<FRF_KBDS;i++){
        struct frf_kbd *k=&frf_kbd[i];
        if(!k->addr || !k->pending || k->busy || (uint32_t)(now-k->last_ms)<150u)continue;
        k->last_ms=now;
        if(!tuh_hid_mounted(k->addr,k->idx)){ k->pending=0; continue; }
        k->wire=k->desired;
        if(tuh_hid_set_report(k->addr,k->idx,0,HID_REPORT_TYPE_OUTPUT,&k->wire,1u)){
            k->busy=1;
            k->tries++;
        }else if(++k->tries>=3u)k->pending=0;
        return;                     /* one request at a time */
    }
}
#include "../frf_mouse_merge.h"
static struct frf_mouse_merge frf_mouse_held;
uint32_t frf_tinyusb_mice(void) { return frf_usb_hid_mouse; }
static uint8_t mouse_buttons(uint8_t addr,uint8_t idx,uint8_t buttons)
{
    static uint8_t before;
    const uint8_t all=frf_mouse_merge_report(&frf_mouse_held,addr,idx,buttons);
    const uint8_t pressed=(uint8_t)(all&~before);
    before=all;
    if(pressed&1u)__atomic_add_fetch(&frf_mouse_clicks[0],1u,__ATOMIC_RELAXED);
    if(pressed&2u)__atomic_add_fetch(&frf_mouse_clicks[1],1u,__ATOMIC_RELAXED);
    return all;
}

/* Record RAW successful USB HID packets before any gamepad decoder.
   This identifies controller-synced-but-not-delivered failures. */
static volatile uint32_t frf_hid_rx_count,frf_hid_raw_word0,frf_hid_raw_word1;
static volatile uint32_t frf_r22_rx,frf_r22_len,frf_r22_word0,frf_r22_word1;
static volatile uint32_t frf_r22_addr;
static volatile uint32_t frf_r24_raw24[6];
static volatile uint32_t r29_count01,r29_count03,r29_raw01[7],r29_raw03[7],r33_count02,r33_raw02[7];
void frf_r33_report_counts(uint32_t o[3]){o[0]=r29_count01;o[1]=r33_count02;o[2]=r29_count03;}
static uint8_t frf_r26_ctlbuf[32] __attribute__((aligned(64)));
static uint8_t frf_r26_ctlpending;
static uint32_t frf_r26_ctltime,frf_r26_lastrx_ms,frf_r26_ctlattempt,frf_r26_ctlok,frf_r26_ctlfail;
extern volatile uint8_t frf_r26_receiver_addr;
extern volatile uint8_t frf_r26_receiver_idx;
static uint32_t frf_r22_host_ticks;
extern volatile struct frf_um_shared *frf_um_host;
extern void frf_r25_poll_stats(uint32_t*);
static void frf_r22_publish(uint32_t now)
{
    volatile struct frf_um_shared *s=
        __atomic_load_n(&frf_um_host,__ATOMIC_ACQUIRE);
    if(!s || s->magic!=FRF_UM_MAGIC) return;
    volatile struct frf_r22_diag *d=
        (volatile struct frf_r22_diag *)((volatile uint8_t*)s+FRF_R22_DIAG_OFFSET);
    uint32_t g[4]={0};
    aga_virtual_joy_link_stats(g);
    uint32_t seq=d->magic==FRF_R22_DIAG_MAGIC?d->sequence:0u;
    if(seq&1u)++seq;
    d->sequence=seq+1u; /* write in progress: odd */
    __atomic_thread_fence(__ATOMIC_RELEASE);
    d->version=FRF_R22_DIAG_VERSION;
    d->tick_ms=now;d->host_ticks=frf_r22_host_ticks;
    d->pad_count=frf_tinyusb_gamepad_count();
    d->receiver_addr=frf_r22_addr;
    d->receiver_hid_rx=frf_r22_rx;
    d->receiver_len=frf_r22_len;
    d->receiver_word0=frf_r22_word0;
    d->receiver_word1=frf_r22_word1;
    d->hid_rx_total=frf_hid_rx_count;
    d->compat_rx=frf_r20_seen()+frf_r27_seen();
    d->compat_valid=frf_r20_valid()+frf_r27_ok();
    d->compat_rejected=frf_r20_rejected()+frf_r27_bad();
    d->last_joy_fire=g[0];
    d->host_joy_writes=g[1];
    d->guest_joy_reads=g[2];d->guest_cia_reads=g[3];
    d->msc_present=frf_tinyusb_msc_devices();
    d->msc_blocks=frf_tinyusb_msc_capacity();
    uint32_t kb[5]={0};
    frf_native_usb_keyboard_stats(kb);
    d->kbd_boot_ok=frf_r23_keyboard_report_ok;
    d->kbd_receiver_blocked=frf_r23_gamepad_kbd_blocked;
    d->kbd_bad_length=frf_r23_malformed_kbd;
    d->kbd_last=frf_r23_keyboard_last;
    d->kbd_reports=kb[0];d->kbd_transitions=kb[1];
    d->kbd_held=kb[3];d->kbd_modifiers=kb[2];
    uint32_t depth=0,peak=0,drops=0,ackbad=0,ackok=0;
    frf_vcia_keyboard_stats(&depth,&peak,&drops,&ackbad,&ackok);
    d->kbd_cia_queue=depth;d->kbd_cia_drops=drops;
    d->kbd_cia_timeouts=ackbad;d->kbd_cia_acks=ackok;
    for(unsigned i=0;i<6u;i++) d->raw24[i]=frf_r24_raw24[i];
    uint32_t poll[4];frf_r25_poll_stats(poll);for(unsigned i=0;i<4u;i++)d->poll_stats[i]=poll[i];
    d->ctrl_stats[0]=frf_r26_ctlattempt;d->ctrl_stats[1]=frf_r26_ctlok;
    d->ctrl_stats[2]=frf_r26_ctlfail;d->ctrl_stats[3]=frf_r26_ctlpending;
    d->id01_count=r29_count01;d->id03_count=r29_count03;
    extern void frf_pad_port_snapshot(uint32_t[4]);
    uint32_t physical[4]={0};frf_pad_port_snapshot(physical);
    d->pad_button_bits[0]=physical[0];d->pad_joy_fire[0]=physical[1];
    d->pad_button_bits[1]=physical[2];d->pad_joy_fire[1]=physical[3];
    d->hid_mounts=frf_usb_hid_interfaces;
    d->hid_retries=frf_hid_retry_attempts;
    d->hid_retry_ok=frf_hid_retry_ok;
    d->hid_retry_failed=frf_hid_retry_failed;
    d->hid_transfer_errors=frf_hid_xfer_error_count();
    d->usb_device_mounts=frf_usb_enumerations;
    d->enum_failures=frf_enum_failed_xfers;
    d->id02_count=r33_count02;
    for(unsigned i=0;i<7u;i++)d->id02_raw[i]=r33_raw02[i];
    for(unsigned i=0;i<7u;i++){d->id01_raw[i]=r29_raw01[i];d->id03_raw[i]=r29_raw03[i];}
    __atomic_thread_fence(__ATOMIC_RELEASE);
    d->sequence=seq+2u;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    d->magic=FRF_R22_DIAG_MAGIC;
}

static volatile uint32_t frf_hid_meta,frf_hid_source;
static uint32_t pack4(const uint8_t *p,uint16_t n,uint16_t start)
{
    uint32_t v=0;
    for(unsigned i=0;i<4 && start+i<n;++i)
        v|=((uint32_t)p[start+i]) << (24u-8u*i);
    return v;
}

static volatile uint32_t frf_usb_ctrl_len_wire,frf_usb_ctrl_len_cpu;
void frf_pi3_trace_control_length(uint16_t wire,uint16_t cpu) {
    frf_usb_ctrl_len_wire=(uint32_t)wire;
    frf_usb_ctrl_len_cpu=(uint32_t)cpu;
}
/* CPU1 HCD first-transaction register telemetry (no logging from ISR). */
static volatile uint32_t frf_pi3_ep_raw,frf_pi3_ep_mps,frf_pi3_desc_mps;
static volatile uint32_t frf_pi3_xfer_raw,frf_pi3_xfer_size,frf_pi3_xfer_packets;
extern void frf_post_native_usb_ep0(unsigned hcchar,unsigned hctsiz);
void frf_pi3_trace_ep(uint32_t raw,uint32_t cached_mps,uint32_t desc_mps) {
    if(!frf_pi3_ep_raw) {
        frf_pi3_ep_raw=raw;
        frf_pi3_ep_mps=cached_mps;
        frf_pi3_desc_mps=desc_mps;
    }
}
void frf_pi3_trace_xfer(uint32_t raw,uint32_t size,uint32_t packets,
                        uint32_t mps,uint32_t len) {
    (void)mps;(void)len;
    if(!frf_pi3_xfer_raw) {
        frf_pi3_xfer_raw=raw;
        frf_pi3_xfer_size=size;
        frf_pi3_xfer_packets=packets;
        frf_post_native_usb_ep0(raw,size);
    }
}
static volatile uint32_t frf_enum_fail_state,frf_enum_fail_result;
static volatile uint32_t frf_enum_failed_xfers,frf_enum_success_xfers;
/* Non-invasive, CPU1-owned topology telemetry for the POST screenshot. */
void frf_rc17_usb_snapshot(uint32_t out[11]){
    if(!out)return;
    out[0]=frf_rc17_switch_iface;
    out[1]=frf_rc17_switch_bind;
    out[2]=frf_rc17_last_unbound;
    out[3]=frf_rc17_msc_iface;
    out[4]=((frf_enum_fail_state&0xffffu)<<16)|
           (frf_enum_fail_result&0xffffu);
    out[5]=frf_rc17_ifaces_scanned;
    for(unsigned i=0;i<4u;i++)out[6u+i]=frf_hub_ports[i];
    out[10]=frf_enum_failed_xfers;
}

/* Called from TinyUSB's actual USB enumeration transfer completion,
   never from a synthetic test or timed retry. */
void frf_tinyusb_enum_observe(uint32_t state,uint32_t result)
{
    if(result==0u) ++frf_enum_success_xfers;
    else {
        ++frf_enum_failed_xfers;
        frf_enum_fail_state=state;
        frf_enum_fail_result=result;
    }
}

uint32_t tusb_time_millis_api(void)
{
    uint64_t now,hz;
    __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(now));
    __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(hz));
    if(!hz) return 0;
    return (uint32_t)((now/(uint64_t)hz)*1000u+
                      ((now%(uint64_t)hz)*1000u)/(uint64_t)hz);
}

/* TinyUSB port-specific fixed-register FIFO access. DO NOT rely on the
 * BE CPU's uint32_t pointer storage order for little-endian USB FIFO words.
 * Each access is a four-byte, 32-bit bus transfer to a fixed MMIO address.
 */
void tu_hwfifo_write(volatile void *fifo,const uint8_t *src,
                     uint16_t len,const tu_hwfifo_access_t *mode)
{
    (void)mode;
    for(uint16_t i=0;i<len;i=(uint16_t)(i+4u)) {
        uint32_t word=0;
        for(uint16_t j=0;j<4u && i+j<len;++j)
            word |= (uint32_t)src[i+j] << (8u*j);
        __asm__ volatile("dmb oshst" ::: "memory");
        *(volatile uint32_t *)fifo=__builtin_bswap32(word);
    }
    __asm__ volatile("dsb oshst" ::: "memory");
}
void tu_hwfifo_read(const volatile void *fifo,uint8_t *dst,
                    uint16_t len,const tu_hwfifo_access_t *mode)
{
    (void)mode;
    for(uint16_t i=0;i<len;i=(uint16_t)(i+4u)) {
        uint32_t word=__builtin_bswap32(*(const volatile uint32_t *)fifo);
        __asm__ volatile("dmb oshld" ::: "memory");
        for(uint16_t j=0;j<4u && i+j<len;++j)
            dst[i+j]=(uint8_t)(word >> (8u*j));
    }
}
/* Standard USB-MIDI class, separate from Roland vendor-specific UA-700. */
#include "class/midi/midi_host.h"
extern void frf_ua700_generic_mount(uint8_t addr);
extern void frf_ua700_generic_unmount(uint8_t addr);
extern void frf_ua700_generic_receive(const uint8_t pkt[4]);
void tuh_midi_mount_cb(uint8_t idx,const tuh_midi_mount_cb_t *info)
{
    if(info) {
        frf_ua700_generic_mount(info->daddr);
        kprintf("[MIDI] generic class mount idx=%u addr=%u cables=%u\n",
          idx,info->daddr,info->rx_cable_count);
    }
}
void tuh_midi_umount_cb(uint8_t idx)
{
    tuh_itf_info_t inf;
    if(tuh_midi_itf_get_info(idx,&inf))
        frf_ua700_generic_unmount(inf.daddr);
}
/* USB-MIDI joined to the Amiga's serial port; the UAM1 mailbox gets the same packets as before. */
#include "../frf_usb_serial_midi.h"
extern int frf_ua700_midi_out_ready(void);          /* -1 absent, 0 busy, 1 ready */
extern void frf_ua700_midi_out(const uint8_t pkt[4]);
extern void frf_ua700_midi_out_flush(void);
static void midi_send(const uint8_t pkt[4])
{
    for(uint8_t i=0;i<CFG_TUH_MIDI;i++)
        if(tuh_midi_mounted(i) && tuh_midi_get_tx_cable_count(i))(void)tuh_midi_packet_write(i,pkt);
    if(frf_ua700_midi_out_ready()>0)frf_ua700_midi_out(pkt);
}
static int midi_ready(void)
{
    static uint32_t since; static bool waiting;
    bool room=frf_ua700_midi_out_ready()!=0;
    for(uint8_t i=0;i<CFG_TUH_MIDI;i++)
        if(tuh_midi_mounted(i) && tuh_midi_get_tx_cable_count(i) && tuh_midi_packet_write_room(i)<4u)room=false;
    const uint32_t now=tusb_time_millis_api();
    if(room){ waiting=false; return 1; }
    if(!waiting){ waiting=true; since=now; }
    return now-since>500u;                          /* an interface that takes nothing must not block the others */
}
static void frf_generic_midi_service(void)
{
    uint8_t pkt[4];
    static uint32_t stuck; static bool full;
    uint8_t n=frf_ua700_midi_out_ready()>=0?1u:0u;
    for(uint8_t i=0;i<CFG_TUH_MIDI;i++)if(tuh_midi_mounted(i))++n;
    frf_midi_link.present=n;
    if(!n)frf_midi_link.to_usb_t=frf_midi_link.to_usb_h;
    else {
        frf_midi_service(midi_send,midi_ready);
        for(uint8_t i=0;i<CFG_TUH_MIDI;i++)if(tuh_midi_mounted(i))(void)tuh_midi_write_flush(i);
        frf_ua700_midi_out_flush();
    }
    /* The wire is slower than USB: wait for the Amiga, but not for one that stopped listening. */
    if(frf_midi_room()<3u){
        const uint32_t now=tusb_time_millis_api();
        if(!full){ full=true; stuck=now; }
        if(now-stuck<500u)return;
    }else full=false;
    for(uint8_t idx=0;idx<CFG_TUH_MIDI;idx++) {
        uint32_t limit=32u;
        while(limit-- && tuh_midi_packet_read(idx,pkt))
            { frf_ua700_generic_receive(pkt); if(!full && frf_midi_room()<3u)break; }
    }
}
void tuh_mount_cb(uint8_t daddr)
{
    uint16_t vid=0,pid=0;
    (void)tuh_vid_pid_get(daddr,&vid,&pid);
    frf_usb_enumerations++;
    frf_post_native_usb_device_event(daddr,((uint32_t)vid<<16)|pid,0u,1u);
    kprintf("[FRF-TINYUSB] USB device mount addr=%u VID=%04x PID=%04x\\n",daddr,vid,pid);
}
void tuh_umount_cb(uint8_t daddr)
{
    frf_post_native_usb_device_event(daddr,0u,0u,0u);
    kprintf("[FRF-TINYUSB] device removed address=%u\\n",daddr);
}
void tuh_hid_mount_cb(uint8_t addr,uint8_t idx,
                       const uint8_t *descriptor,uint16_t descriptor_len)
{
    (void)descriptor;(void)descriptor_len;
    const uint8_t protocol=tuh_hid_interface_protocol(addr,idx);
    struct frf_mouse_bridge *m=mouse_state(addr,idx);
    if(m) {
        *m=(struct frf_mouse_bridge){0};
        if(protocol==HID_ITF_PROTOCOL_MOUSE) {
            uint16_t vid=0,pid=0;
            tusb_desc_device_t dev;
            /* The Pi4 R146 opt-in device reports VID zero. Do not use the
               public TinyUSB accessor alone: it rejects VID zero and
               erases the PID. Read the cached descriptor, like Pi4. */
            int identity=tuh_descriptor_get_device_local(addr,&dev) &&
                frf_mouse_device_identity((const uint8_t*)&dev,sizeof dev,&vid,&pid);
            if(!identity)identity=tuh_vid_pid_get(addr,&vid,&pid);
            /* Preserve exact Pi4 opt-in, but use the same validated relative
               descriptor decoder for other wheel-capable boot mice. */
            m->eligible=(identity && frf_native_usb_mouse_3825_report_ready_for(&m->layout,vid,pid,descriptor,descriptor_len)) ||
                        frf_mouse_report_ready(&m->layout,descriptor,descriptor_len);
            __atomic_store_n(&mouse_vidpid,((uint32_t)vid<<16)|pid,__ATOMIC_RELAXED);
            __atomic_store_n(&mouse_eligible,m->eligible,__ATOMIC_RELAXED);
            if(m->eligible && tuh_hid_get_protocol(addr,idx)==HID_PROTOCOL_REPORT) {
                m->mode=1;m->tried=3;
                __atomic_store_n(&mouse_mode,1,__ATOMIC_RELAXED);
            } else __atomic_store_n(&mouse_mode,0,__ATOMIC_RELAXED);
            if(!m->eligible && frf_native_usb_mouse_set_descriptor_for(&m->layout,descriptor,descriptor_len))
                m->passive=frf_mouse_passive_layout(&m->layout);
            kprintf("[RC22-MOUSE] VID:PID=%04x:%04x desc=%u exact=%u passive=%u\n",vid,pid,descriptor_len,m->eligible,m->passive);
        }
    }
    const uint32_t pad_before=frf_tinyusb_gamepad_count();
    frf_tinyusb_pad_mount(addr,idx,descriptor,descriptor_len);
    uint16_t pad_vid=0,pad_pid=0;
    if(tuh_vid_pid_get(addr,&pad_vid,&pad_pid) &&
       pad_vid==0x057eu && pad_pid==0x2009u)
        frf_r40a_hid_desc_length=descriptor_len;
    if(pad_vid && frf_pad_is_dyonder(pad_vid,pad_pid)) {
       const uint32_t subtype=(pad_pid==0x0576u)?4u:5u;
       frf_post_native_usb_vendor_probe(((uint32_t)pad_vid<<16)|pad_pid,
                0x03000000u|(uint32_t)idx,subtype);
    }
    if(protocol==HID_ITF_PROTOCOL_NONE &&
       pad_before==frf_tinyusb_gamepad_count()) {
        uint16_t vid=0,pid=0;
        (void)tuh_vid_pid_get(addr,&vid,&pid);
        /* Helpful when class 03 device has an unrecognised descriptor:
           class=03, subtype=00, protocol=00, interface index in low byte.
           A R13 photo can identify it even if PAD remains zero. */
        frf_post_native_usb_vendor_probe(((uint32_t)vid<<16)|pid,
                                           0x03000000u|idx,3u);
    }
    /* Log every HID device separately: the previous R14 panel only
       displayed the LAST vendor interface, possibly an unrelated drive. */
    frf_post_native_usb_device_event(addr,
        ((uint32_t)pad_vid<<16)|pad_pid,
        0x03000000u|((uint32_t)protocol<<8)|idx,2u);
    frf_usb_hid_interfaces++;
    if(protocol==HID_ITF_PROTOCOL_KEYBOARD) {
        uint16_t v=0,p=0;
        (void)tuh_vid_pid_get(addr,&v,&p);
        if(v!=0x057eu || p!=0x2009u) {
            frf_usb_hid_keyboard++;
            frf_r23_keyboard_last_mount=((uint32_t)addr<<16)|idx;
            struct frf_kbd *k=kbd_find(addr,idx);
            if(!k)k=kbd_find(0,0);
            uint8_t id=0;                   /* some keyboards keep their report id even in boot protocol */
            for(uint16_t i=0;i+1u<descriptor_len && i<24u;){
                if(descriptor[i]==0x85u){ id=descriptor[i+1u]; break; }
                const uint8_t sz=descriptor[i]&3u; i=(uint16_t)(i+1u+(sz==3u?4u:sz));
            }
            if(k)*k=(struct frf_kbd){.report_id=id,.addr=addr,.idx=idx,.done=0xffu,.pending=1,
                .desired=frf_native_usb_keyboard_led_mask(),.last_ms=tusb_time_millis_api()-150u};
        } else ++frf_r23_gamepad_kbd_blocked;
    }
    else if(protocol==HID_ITF_PROTOCOL_MOUSE) {
        frf_usb_hid_mouse++;
        frf_usb_mouse_present=1;
    }
    if(frf_usb_hid_keyboard || frf_usb_hid_mouse)
        frf_post_native_usb_stage(7,0,((uint32_t)frf_usb_hid_keyboard<<16)|
                                  frf_usb_hid_mouse,frf_usb_enumerations);
    frf_hid_watch_mount(addr,idx);
    (void)tuh_hid_receive_report(addr,idx);
}
void tuh_hid_set_protocol_complete_cb(uint8_t addr,uint8_t idx,uint8_t protocol)
{
    struct frf_mouse_bridge *m=mouse_state(addr,idx);
    if(!m || !m->pending)return;
    m->pending=0;
    m->mode=(protocol==HID_PROTOCOL_REPORT);
    m->bad=0;
    __atomic_store_n(&mouse_mode,m->mode,__ATOMIC_RELAXED);
    (void)tuh_hid_receive_report(addr,idx);
}
void tuh_hid_get_report_complete_cb(uint8_t a,uint8_t idx,uint8_t id,uint8_t type,uint16_t len)
{
    (void)id;
    if(a!=frf_r26_receiver_addr || idx!=frf_r26_receiver_idx || type!=HID_REPORT_TYPE_INPUT)return;
    frf_r26_ctlpending=0;
    if(len==24u && frf_r20_compat_receive(a,idx,frf_r26_ctlbuf,len)) {
        ++frf_r26_ctlok;
    } else ++frf_r26_ctlfail;
}
void tuh_hid_umount_cb(uint8_t addr,uint8_t idx)
{
    frf_hid_watch_unmount(addr,idx);
    struct frf_mouse_bridge *m=mouse_state(addr,idx);
    if(m)*m=(struct frf_mouse_bridge){0};
    struct frf_kbd *k=kbd_find(addr,idx);
    if(k) {
        /* Release what this keyboard held; keys held on another one stay down. */
        *k=(struct frf_kbd){0};
        bool more=false;
        for(unsigned i=0;i<FRF_KBDS;i++)if(frf_kbd[i].addr)more=true;
        if(more)kbd_merge(); else frf_native_usb_keyboard_force_release();
        if(frf_usb_hid_keyboard)--frf_usb_hid_keyboard;
        if(frf_r23_keyboard_last_mount==(((uint32_t)addr<<16)|idx))frf_r23_keyboard_last_mount=0u;
    }
    if(tuh_hid_interface_protocol(addr,idx)==HID_ITF_PROTOCOL_MOUSE){
        if(frf_usb_hid_mouse)--frf_usb_hid_mouse;
        aga_virtual_mouse_update(0,0,frf_mouse_merge_gone(&frf_mouse_held,addr,idx)&7u);
    }
    if(frf_r26_receiver_addr==addr && idx==frf_r26_receiver_idx)frf_r26_ctlpending=0;
    frf_tinyusb_pad_unmount(addr,idx);
}
void tuh_hid_report_received_cb(uint8_t addr,uint8_t idx,
                                const uint8_t *data,uint16_t len)
{
    const uint8_t protocol=tuh_hid_interface_protocol(addr,idx);
    extern int frf_tinyusb_pad_has(uint8_t,uint8_t);
    if(protocol!=HID_ITF_PROTOCOL_KEYBOARD && !frf_tinyusb_pad_has(addr,idx)) {
        uint16_t v=0,p=0;
        if(tuh_vid_pid_get(addr,&v,&p) && v==0x220du && p==0x330cu && len==27u && data && data[0]>=1u && data[0]<=3u)
        {
            frf_tinyusb_pad_mount(addr,idx,0,0);
            if(frf_tinyusb_pad_has(addr,idx)){
                extern void frf_r34_note_late(void);
                frf_r34_note_late();
            }
        }
    }
    extern void frf_usb_target_capture(uint8_t,uint8_t,const uint8_t*,uint16_t);
    extern int frf_tinyusb_pad_port2_owner(uint8_t,uint8_t);
    if(frf_tinyusb_pad_port2_owner(addr,idx))
        frf_usb_target_capture(addr,idx,data,len);
    frf_usb_packet_capture(1u,addr,idx,data,len);
    ++frf_hid_rx_count;
    if(len==27u && (data[0]==1u || data[0]==2u || data[0]==3u)){
        uint16_t v=0,pid=0;
        if(tuh_vid_pid_get(addr,&v,&pid) && v==0x220du && pid==0x330cu){
            volatile uint32_t *dst=data[0]==1u?r29_raw01:(data[0]==2u?r33_raw02:r29_raw03);
            for(unsigned k=0;k<7u;k++)dst[k]=pack4(data,len,(uint16_t)(k*4u));
            if(data[0]==1u)++r29_count01;
            else if(data[0]==2u)++r33_count02;
            else ++r29_count03;
        }
    }
    {
        uint16_t vid=0,pid=0;
        if(tuh_vid_pid_get(addr,&vid,&pid) &&
           ((vid==0x057eu && pid==0x2009u) ||
            (vid==0x220du && pid==0x330cu && len==27u && (data[0]==1u || data[0]==2u || data[0]==3u)))) {
            ++frf_r22_rx;
            frf_r26_lastrx_ms=tusb_time_millis_api();
            frf_r22_addr=((uint32_t)addr<<16)|idx;
            frf_r22_len=len;
            frf_r22_word0=pack4(data,len,0u);
            frf_r22_word1=pack4(data,len,4u);
            if(len>=24u) for(unsigned i=0;i<6u;i++)
                frf_r24_raw24[i]=pack4(data,len,(uint16_t)(4u*i));
        }
    }
    frf_hid_meta=((uint32_t)len<<16)|((uint32_t)(len?data[0]:0u)<<8)|protocol;
    frf_hid_source=((uint32_t)addr<<16)|idx;
    frf_hid_raw_word0=pack4(data,len,0u);
    frf_hid_raw_word1=pack4(data,len,4u);
    extern int frf_r30_descriptor_receiver(uint8_t,uint8_t);
    if(frf_r30_descriptor_receiver(addr,idx)) {
        frf_tinyusb_pad_report(addr,idx,data,len);
        if(tuh_hid_receive_ready(addr,idx))(void)tuh_hid_receive_report(addr,idx);
        return;
    }
    if(frf_r27_receive(addr,idx,data,len)) {
        if(tuh_hid_receive_ready(addr,idx))(void)tuh_hid_receive_report(addr,idx);
        return;
    }
    if(frf_r20_compat_receive(addr,idx,data,len)) {
        /* The CPU1 task schedules the next controller read in 10ms;
           do not recursively saturate USB host channels here. */
        return;
    }
    /* A real descriptor-backed gamepad can expose an HID boot-mouse
       interface in a composite controller. Don't interpret stick
       and button reports as boot mouse movements. */
    if(frf_r19_hid_mapped_interface(addr,idx)) {
        frf_tinyusb_pad_report(addr,idx,data,len);
        (void)tuh_hid_receive_report(addr,idx);
        return;
    }
    /* Dyonder ID1 joystick and ID5 relative mouse can share the very
       same Boot-Mouse HID interface. Route by report ID before applying
       the ordinary three-byte boot-mouse decoding. */
    const int dyonder=frf_tinyusb_pad_is_dyonder_interface(addr,idx);
    if(dyonder) {
        frf_tinyusb_pad_report(addr,idx,data,len);
        if(len>=4u && data[0]==5u && protocol==HID_ITF_PROTOCOL_MOUSE) {
            const uint8_t buttons=data[1];
            aga_virtual_mouse_update((int)(int8_t)data[2],
                                     (int)(int8_t)data[3],mouse_buttons(addr,idx,buttons&7u));
            frf_usb_mouse_seen=1;
            frf_usb_mouse_buttons=buttons;
            ++frf_usb_reports;
        }
        (void)tuh_hid_receive_report(addr,idx);
        return;
    }
    if(protocol==HID_ITF_PROTOCOL_KEYBOARD) {
        uint16_t vid=0,pid=0;
        (void)tuh_vid_pid_get(addr,&vid,&pid);
        const struct frf_kbd *kb=kbd_find(addr,idx);
        if(len==9u && kb && kb->report_id && data[0]==kb->report_id){ data++; len=8u; }
        if(frf_r23_keyboard_allowed(vid,pid,protocol,len)) {
            kbd_report(addr,idx,data);
            kbd_led_update();
            ++frf_usb_reports;
            ++frf_r23_keyboard_report_ok;
            frf_r23_keyboard_last=((uint32_t)addr<<16)|idx;
        } else if(vid==0x057eu && pid==0x2009u) {
            ++frf_r23_gamepad_kbd_blocked;
        } else {
            ++frf_r23_malformed_kbd;
        }
    } else if(protocol==HID_ITF_PROTOCOL_MOUSE && (len>=3u ||
              (mouse_state(addr,idx) && mouse_state(addr,idx)->mode))) {
        struct frf_mouse_bridge *m=mouse_state(addr,idx);
        uint8_t normal[4];
        const unsigned wire_len=len;
        __atomic_store_n(&mouse_last_len,wire_len,__ATOMIC_RELAXED);
        if(m && m->mode) {
            if(!frf_native_usb_mouse_decode_for(&m->layout,data,len,normal)) {
                if(m->bad<2u)++m->bad;
                if(m->bad>=2u) {
                    m->pending=1;
                    if(tuh_hid_set_protocol(addr,idx,HID_PROTOCOL_BOOT))return;
                    m->pending=0;
                }
                (void)tuh_hid_receive_report(addr,idx);
                return;
            }
            m->bad=0;
            data=normal;len=4u;
        }
        uint8_t buttons=data[0];
        aga_virtual_mouse_update((int)(int8_t)data[1],
                                 (int)(int8_t)data[2],mouse_buttons(addr,idx,buttons&7u));
        frf_usb_mouse_seen=1;
        frf_usb_mouse_buttons=buttons;
        frf_usb_reports++;
        if(m && m->mode) mouse_wheel((int)(int8_t)data[3]);
        else mouse_wheel(frf_mouse_boot_wheel(m?&m->layout:0,data,wire_len));
        if(m && m->eligible && m->tried<3u && !m->mode &&
           tuh_hid_get_protocol(addr,idx)==HID_PROTOCOL_BOOT) {
            ++m->tried;m->pending=1;
            /* A busy EP0 submission is not a device rejection. Retry
               on up to two subsequent completed boot reports. Once
               actually submitted, never repeat the mode switch. */
            if(tuh_hid_set_protocol(addr,idx,HID_PROTOCOL_REPORT)){m->tried=3;return;}
            m->pending=0;
        }
    }
    /* Generic Desktop Gamepad/Joystick report interfaces, independent
       of keyboard/mouse boot protocol. */
    frf_tinyusb_pad_report(addr,idx,data,len);
    (void)tuh_hid_receive_report(addr,idx);
}
void tuh_msc_mount_cb(uint8_t addr)
{
    frf_tinyusb_msc_mount(addr);
    uint16_t vid=0,pid=0;
    (void)tuh_vid_pid_get(addr,&vid,&pid);
    frf_post_native_usb_device_event(addr,((uint32_t)vid<<16)|pid,
                                      0x08065000u,3u);
    ++frf_usb_storage;
    kprintf("[FRF-TINYUSB] MSC device enumerated address=%u; guest disk not mapped\\n",addr);
}
void tuh_msc_umount_cb(uint8_t addr)
{
    frf_tinyusb_msc_unmount(addr);
    if(frf_usb_storage) --frf_usb_storage;
}
static uint32_t pi3_dwc2_read(unsigned offset)
{
    uint32_t raw=*(volatile uint32_t *)(uintptr_t)(0xf2980000u+offset);
    __asm__ volatile("dmb oshld" ::: "memory");
    return __builtin_bswap32(raw);
}
static void frf_post_pi3_live(uint32_t port)
{
    const uint32_t a[11]={frf_usb_hid_keyboard,frf_usb_hid_mouse,
        frf_tinyusb_gamepad_count(),frf_usb_hid_interfaces,frf_usb_enumerations,
        post_hub_seen,port,frf_tinyusb_msc_devices(),frf_enum_failed_xfers,
        frf_tinyusb_msc_capacity(),post_last_vidpid};
    frf_post_pi3_summary(a);
}
#include "frf_usb_owner.h"
#include "../../frf_bt/frf_bt.h"
extern void frf_core1_service(void);      /* arm/aga_hdmi.c */
/* The ROM's USB stack is to have the controller: leave nothing pressed, no drive and no transfer behind. Does not return then. */
static void frf_usb_let_go(void)
{
    extern void aga_virtual_mouse_update(int,int,unsigned),aga_virtual_joy_set(int,uint16_t,int),aga_virtual_pad_buttons(int,uint32_t);
    extern void frf_native_usb_keyboard_force_release(void),frf_msc_release(void),frf_xpad_lend_close(uint8_t);
    extern int frf_msc_quiet(void);
    volatile uint8_t *const r=(volatile uint8_t*)(uintptr_t)0xf2980000u;
#define OUT(o,v) do{ *(volatile uint32_t*)(r+(o))=__builtin_bswap32(v); __asm__ volatile("dsb sy":::"memory"); }while(0)
#define UNTIL(c,ms) for(uint32_t t_=tusb_time_millis_api();!(c) && (uint32_t)(tusb_time_millis_api()-t_)<(ms);)__asm__ volatile("yield")
    if(!frf_usb_stop_wanted() || !frf_msc_quiet())return;       /* written data first */
    if(!frf_usb_stop_begin())return;
    frf_native_usb_keyboard_force_release();
    aga_virtual_mouse_update(0,0,0u);
    for(int p=0;p<2;p++){aga_virtual_joy_set(p,0u,0);aga_virtual_pad_buttons(p,0u);}
    frf_msc_release();
    OUT(0x018u,0u);                                              /* GINTMSK */
    for(unsigned n=0;n<8u;n++){                                  /* the channels that still have a transfer */
        const uint32_t at=0x500u+n*0x20u,c=pi3_dwc2_read(at);
        if(!(c>>31))continue;
        OUT(at,c|(1u<<30)); UNTIL(!(pi3_dwc2_read(at)>>31),10u);
    }
    OUT(0x008u,pi3_dwc2_read(0x008u)&~1u);                       /* no interrupts to the ARM */
    OUT(0x440u,pi3_dwc2_read(0x440u)&~((1u<<12)|0x2eu));         /* port power off; the bits written 1 to clear stay */
    UNTIL(0,100u);
    UNTIL(pi3_dwc2_read(0x010u)>>31,100u);                       /* bus idle, then the core's own reset */
    OUT(0x010u,1u); UNTIL(!(pi3_dwc2_read(0x010u)&1u),100u);
    UNTIL(0,100u);
    kprintf("[FRF-TINYUSB] stopped, GRSTCTL=%08x\n",pi3_dwc2_read(0x010u));
    for(uint8_t d=1;d<=CFG_TUH_DEVICE_MAX;d++){                  /* our decoders start again, with the ROM's devices */
        for(uint8_t i=0;i<CFG_TUH_HID;i++)if(tuh_hid_mounted(d,i))tuh_hid_umount_cb(d,i);
        frf_xpad_lend_close(d);
    }
    frf_lend_begin();
    frf_usb_stop_done();
    for(;;){ frf_tinyusb_msc_service(); for(unsigned i=0;i<64u;i++){ frf_core1_service(); frf_bt_poll(); frf_lend_step(); for(unsigned k=0;k<16u;k++)__asm__ volatile("yield"); } }   /* tells usbmass.device: no drives */
#undef OUT
#undef UNTIL
}
void frf_tinyusb_host_main(void)
{
    /* Dump actual Synopsys ID and GHWCFG2 before changing the core. */
    frf_post_native_usb_stage(2,0,pi3_dwc2_read(0x040u),
                               pi3_dwc2_read(0x048u));
    /* Core selection and VBUS request were already done on CPU1 above. */
    const tusb_rhport_init_t pi3_host={.role=TUSB_ROLE_HOST,.speed=TUSB_SPEED_HIGH};
    int ok=tuh_rhport_init(0,&pi3_host);
    /* Show actual GUSBCFG PHY mode, HPRT and PCGCCTL power status;
       a successful return from hcd_init alone cannot prove port power. */
    uint32_t port_raw=pi3_dwc2_read(0x440u);
    frf_post_native_usb_ahb(pi3_dwc2_read(0x008u)); /* DMAEN bit5 */
    frf_post_native_usb_stage(3,ok?0:-1,
                              pi3_dwc2_read(0x00cu),port_raw);
    if(!ok) {
        frf_boot_stage(10);
        __atomic_store_n(&frf_usb_boot_ready,1u,__ATOMIC_RELEASE);
        __asm__ volatile("sev" ::: "memory");
        for(;;){ frf_core1_service(); __asm__ volatile("yield"); }
    }
    /* Pi 3B's internal LAN9514 USB hub is physically connected before
       our standalone CPU1 USB worker starts. A connection-change edge may
       therefore have occurred before DWC2 interrupt masks were enabled.
       TinyUSB otherwise waits forever for an edge that will never arrive.
       Seed a root attach based on current HPRT connect status. */
    bool connected_before=hcd_port_connect_status(0);
    port_raw=pi3_dwc2_read(0x440u);
    /* Stage 4 shows raw HPRT (DETAIL), PCGCCTL (AUX).
       RC=-6 means HPRT_PWR didn't latch, RC=-7 means powered but
       no device connected to the root PHY (internal hub absent).
       Neither status is treated as HID success. */
    int port_rc=(port_raw&(1u<<12)) ?
                (connected_before?0:-7) : -6;
    frf_post_native_usb_stage(4,port_rc,port_raw,
                               pi3_dwc2_read(0xe00u));
    if(connected_before) {
        hcd_event_device_attach(0,false);
    }
    /* Initial HID enumeration is asynchronous in TinyUSB. The old code
       told CPU0 USB was ready BEFORE running a single event/task pass, so
       Kickstart could begin with no installed USB HID interface at all.
       Keep guest boot gated for a maximum of 5s or until a real keyboard
       or mouse class mount callback. This does not invent a device: only
       tuh_hid_mount_cb() sets these flags. */
    const uint32_t enumeration_started=tusb_time_millis_api();
#ifdef FRF_USB_DIAG_HOLD
    uint32_t next_live_draw=enumeration_started;
    uint32_t usb_task_ticks=0;
#endif
    bool guest_released=false;
    bool last_connected=connected_before;
    uint32_t last_rescan=enumeration_started;
    uint32_t root_attach_attempts=connected_before?1u:0u;
    uint32_t last_msc_post=~0u,last_pad_post=~0u,last_capacity_post=~0u;
    uint32_t last_link_draw=0u;
    uint32_t last_ua700_log=0u;
    uint32_t last_r22_publish=0u;
    uint32_t last_dy_ok=~0u,last_dy_ignore=~0u,last_dy_post=0u;
    /* CPU1 processes the DWC2 interrupt status in one event/task context.
       Unlike earlier hand-written polling, TinyUSB owns hub TT scheduling.
       On an already-connected root hub, retry enumeration occasionally if
       no USB devices ever mounted. Timed retry avoids endlessly queuing
       duplicate attachment events. */
    for(;;) {
#ifdef FRF_USB_DIAG_HOLD
        /* Observe before TinyUSB clears write-one-to-clear IRQ causes.
           The register values come from real LE MMIO, not the software
           test harness; this holds the Amiga guest while USB is tested. */
        const uint32_t gint_status=pi3_dwc2_read(0x014u);
        const uint32_t gint_mask=pi3_dwc2_read(0x018u);
        const uint32_t observed=gint_status & gint_mask;
        if(observed&(1u<<25)) frf_usb_diag_chan_irq++;
        if(observed&(1u<<24)) frf_usb_diag_port_irq++;
        const uint32_t channel_int=pi3_dwc2_read(0x508u);
        if(channel_int) frf_usb_diag_last_irq=channel_int;
        ++usb_task_ticks;
#endif
        frf_usb_let_go();
        frf_core1_service();
        frf_bt_poll();
        ++frf_r22_host_ticks;
        hcd_int_handler(0,false);
        tuh_task_ext(0,false);
        frf_tinyusb_xpad_task(); /* vendor class Xbox controllers, CPU1 only */
        frf_tinyusb_pad_retry_task(); /* RC9-style initial HID pad retry */
        /* UA-700 diagnostics: max once every 5 s, never from USB IRQ. */
        const uint32_t ua_now=tusb_time_millis_api();
        if((uint32_t)(ua_now-last_ua700_log)>=5000u){
            uint32_t info[5]={0};
            frf_ua700_stats(info);
            if(info[0])
                kprintf("[UA700] dev=%u MIDI RX=%u errors=%u overruns=%u queued=%u\n",
                        info[0],info[1],info[2],info[3],info[4]);
            last_ua700_log=ua_now;
        }

        frf_hid_watch_retry(); /* R38: recover ALL idle HID IN endpoints */
        { extern void frf_hub_watch(uint32_t),frf_hcd_channel_watch(uint32_t); frf_hub_watch(ua_now); frf_hcd_channel_watch(ua_now); }
        { extern void frf_enum_watch(uint32_t); frf_enum_watch(ua_now); }
        frf_kbd_led_service();  /* RC7: sync Caps LED without blocking HID IN */
        /* USPi USBGamePadDeviceGetReport fallback, only when the exact
           receiver has not produced interrupt-IN packets recently. */
        const uint32_t ctl_now=tusb_time_millis_api();
        if(frf_r26_receiver_addr && !frf_r26_ctlpending &&
           (uint32_t)(ctl_now-frf_r26_lastrx_ms)>=800u &&
           (uint32_t)(ctl_now-frf_r26_ctltime)>=500u) {
            frf_r26_ctltime=ctl_now; ++frf_r26_ctlattempt;
            frf_r26_ctlpending=tuh_hid_get_report(frf_r26_receiver_addr,frf_r26_receiver_idx,0u,
                HID_REPORT_TYPE_INPUT,frf_r26_ctlbuf,24u) ? 1u:0u;
            if(!frf_r26_ctlpending) ++frf_r26_ctlfail;
        }
        { extern void frf_files_service(void); frf_files_service(); } /* the menu's ADF files; takes what the drive brought last round */
        frf_tinyusb_msc_service(); /* CPU1 only; services 68k FRUM sector requests */
        frf_generic_midi_service();
        { extern void frf_gw_service(uint32_t); frf_gw_service(ua_now); } /* Greaseweazle */
        frf_ua700_guest_service(); /* MIDI: CPU1 to uncached Z2 guest mailbox */
        /* Only refresh HDMI telemetry at most 4Hz; never draw from
           a USB interrupt callback or on every HID report. */
        const uint32_t dy_ok=frf_tinyusb_dyonder_reports();
        const uint32_t dy_ignore=frf_tinyusb_dyonder_ignored();
        const uint32_t dy_now=tusb_time_millis_api();
        if((uint32_t)(dy_now-last_r22_publish)>=200u) {
            frf_r22_publish(dy_now);
            last_r22_publish=dy_now;
        }
        /* Pi3 HDMI diagnostics only; actual USB ISR callbacks never draw.
           Read-only link telemetry shows four independent stages:
             USB packets -> decoded pad reports -> guest JOY1 state
             -> guest register reads. */
        if((uint32_t)(dy_now-last_link_draw)>=300u) {
            uint32_t g[4]={0};
            aga_virtual_joy_link_stats(g);
            const uint32_t input_link[15]={
                frf_hid_rx_count,frf_hid_source,frf_hid_meta,
                frf_hid_raw_word0,frf_hid_raw_word1,
                frf_tinyusb_xpad_raw_reports(),
                frf_tinyusb_xpad_raw_data0(),
                frf_tinyusb_xpad_raw_data1(),
                frf_tinyusb_xpad_raw_meta(),
                frf_tinyusb_gamepad_reports(),
                dy_ok,g[0],g[1],g[2],g[3]
            };
            if(frf_post_pi3_active())frf_post_pi3_live(pi3_dwc2_read(0x440u));
            frf_post_native_usb_input_trace(input_link,15u);
            uint32_t probe[7]={0};
            frf_tinyusb_vendor_probe_snapshot(probe);
            frf_post_native_usb_probe_trace(probe);
            uint32_t bytes[55]={0};
            frf_usb_packet_capture_snapshot(bytes);
            frf_post_native_usb_packet_bytes(bytes);
            const uint32_t r19[6]={
                frf_r19_hid_packet_count(),
                frf_r19_hid_valid_count(),
                frf_r19_hid_last_joy(),
                frf_r19_hid_last_fire(),
                frf_r19_hid_last_address(),
                frf_r19_hid_field_count()
            };
            frf_post_r19_hid_map(r19);
            const uint32_t r20[6]={
                frf_r20_seen()+frf_r27_seen(),frf_r20_valid()+frf_r27_ok(),
                frf_r20_rejected()+frf_r27_bad(),
                frf_r27_seen()?frf_r27_joy():frf_r20_joy(),
                frf_r27_seen()?frf_r27_fire():frf_r20_fire(),frf_r20_dev()
            };
            frf_post_r20_compat(r20);
            frf_post_r26_get_stats(frf_r26_ctlattempt,frf_r26_ctlok,frf_r26_ctlfail,frf_r26_ctlpending);
            last_link_draw=dy_now;
        }
        if((dy_ok!=last_dy_ok || dy_ignore!=last_dy_ignore) &&
           (uint32_t)(dy_now-last_dy_post)>=250u) {
            frf_post_native_usb_pad_stats(dy_ok,dy_ignore);
            last_dy_ok=dy_ok;last_dy_ignore=dy_ignore;
            last_dy_post=dy_now;
        }
        const uint32_t msc_total=frf_tinyusb_msc_devices();
        const uint32_t pad_total=frf_tinyusb_gamepad_count();
        const uint32_t blocks=frf_tinyusb_msc_capacity();
        if(msc_total!=last_msc_post || pad_total!=last_pad_post ||
           blocks!=last_capacity_post) {
            frf_post_native_usb_peripherals(msc_total,pad_total,blocks);
            last_msc_post=msc_total;
            last_pad_post=pad_total;
            last_capacity_post=blocks;
        }
        /* Reboot only from CPU1 worker context, never inside HID callback,
           and only after a newly pressed Ctrl+LeftShift+F11 chord. */
        if(frf_native_usb_reboot_requested()) {
            kprintf("[FRF-TINYUSB] Ctrl+LeftShift+F11: host reboot\n");
            aga_reboot(0);
        }
        uint32_t now=tusb_time_millis_api();
#ifdef FRF_USB_DIAG_HOLD
        if((int32_t)(now-next_live_draw)>=0) {
            next_live_draw=now+300u;
            uint32_t status[16]={
                pi3_dwc2_read(0x440u), /* HPRT */
                pi3_dwc2_read(0x014u), /* GINTSTS */
                pi3_dwc2_read(0x018u), /* GINTMSK */
                pi3_dwc2_read(0x414u), /* HAINT */
                pi3_dwc2_read(0x500u), /* HC0CHAR */
                pi3_dwc2_read(0x510u), /* HC0SIZE */
                pi3_dwc2_read(0x514u), /* HC0DMA */
                frf_usb_diag_last_irq, /* last nonzero HC0INT */
                pi3_dwc2_read(0x50cu), /* HC0INTMSK */
                usb_task_ticks,       /* host tick progress */
                frf_usb_diag_chan_irq,/* masked HCINT polls seen */
                frf_usb_diag_port_irq,/* masked HPRT IRQ polls seen */
                frf_usb_enumerations,  /* genuine mount callbacks */
                frf_usb_hid_interfaces,/* any HID mount, incl generic */
                ((frf_enum_success_xfers&0xffffu)<<16) |
                   (frf_enum_failed_xfers&0xffffu),
                ((frf_usb_ctrl_len_wire & 0xffffu)<<16)|
                  (frf_usb_ctrl_len_cpu & 0xffffu)
            };
            frf_post_native_usb_trace(status,16u);
        }
#endif
        if(!guest_released &&
           (frf_usb_hid_keyboard || frf_usb_hid_mouse ||
             (uint32_t)(now-enumeration_started)>=5000u)) {
            /* Stage 8 is the handshake checkpoint, NOT a claimed USB mount.
               RC=0 means a real HID mount; RC=-8 means a 5-second timeout.
               A failed mount preserves raw HPRT and PHY configuration. */
            uint32_t mounted=frf_usb_hid_keyboard+frf_usb_hid_mouse;
            uint32_t port=pi3_dwc2_read(0x440u);
            /* Distinguish physical root power (bit 12), physical hub
               presence (bit 0), DMA bus translation and HID timeout.
               All statuses use actual registers and real callback counts. */
            int fail_rc=!(port&(1u<<12)) ? -6 :
                        !(port&1u) ? -7 :
                        frf_usb_dma_invalid_address ? -9 :
                        frf_usb_hid_interfaces ? -12 :
                        frf_usb_enumerations ? -11 :
                        frf_enum_failed_xfers ? -10 : -8;
            uint32_t transfer_failure =
                   (frf_enum_fail_state & 0xffffu)<<16 |
                   (frf_enum_fail_result & 0xffffu);
            frf_post_pi3_live(port);
            frf_post_native_usb_stage(8,mounted?0:fail_rc,
                          mounted?mounted:
                            (fail_rc==-10 ? transfer_failure :
                             (fail_rc==-11 || fail_rc==-12) ? frf_usb_enumerations : port),
                          mounted?frf_usb_enumerations:
                            (fail_rc==-10 ? port :
                             (fail_rc==-11 || fail_rc==-12) ? frf_usb_hid_interfaces :
                             frf_usb_dma_invalid_address ?
                             frf_usb_dma_invalid_address:pi3_dwc2_read(0x00cu)));
            frf_boot_stage(10);
            __atomic_store_n(&frf_usb_boot_ready,1u,__ATOMIC_RELEASE);
            __asm__ volatile("sev" ::: "memory");
            guest_released=true;
        }
        bool connected=hcd_port_connect_status(0);
        if(connected != last_connected) {
            last_connected=connected;
            last_rescan=now;
            if(connected) {
                root_attach_attempts++;
                hcd_event_device_attach(0,false);
                frf_post_native_usb_stage(5,0,1u,root_attach_attempts);
            } else {
                hcd_event_device_remove(0,false);
                frf_post_native_usb_stage(5,-1,0u,root_attach_attempts);
            }
        }
        if(connected && frf_usb_enumerations==0 &&
           (uint32_t)(now-last_rescan)>=6000u &&
           root_attach_attempts<4u) {
            last_rescan=now;
            root_attach_attempts++;
            hcd_event_device_attach(0,false);
            /* A scheduled rescan is not a USB hardware error. */
            frf_post_native_usb_stage(6,0,root_attach_attempts,0);
        }
        __asm__ volatile("yield");
    }
}
