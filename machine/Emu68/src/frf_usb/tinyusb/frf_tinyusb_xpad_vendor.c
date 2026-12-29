/* SPDX-License-Identifier: GPL-2.0-only
 * Native Pi3 TinyUSB vendor controller host driver.
 * Supports wired XInput FF/5D/01 and known wired Xbox One GIP FF/47/D0.
 * CPU1 owns USB requests; no USPi dependency.
 * Inputs are decoded only from a validated data-report signature.
 */
#include <stdint.h>
#include <string.h>
#include "tusb.h"
#include "host/usbh_pvt.h"
#include "frf_xpad_360_wireless.h"
#define FRF_XPAD_MAX 8u   /* one receiver alone has four slots */

struct frf_xpad {
    uint8_t addr,itf,ep_in,ep_out,kind;
    uint8_t configured,in_flight,out_flight,send_init,init_step;
    uint8_t receiver_slot,receiver_connected,receiver_led;
    uint32_t receiver_next_poll;
    uint16_t vid,pid,ep_size;
    uint8_t ep_xfer_type;
    uint32_t packets,errors,decode;
    uint16_t joy; uint8_t shown; uint32_t buttons;
    uint8_t report[64] __attribute__((aligned(64)));
    uint8_t tx[64] __attribute__((aligned(64)));
};
static struct frf_xpad xpads[FRF_XPAD_MAX];
static uint32_t xpad_packets,xpad_errors;
/* Ports are shared with the HID pads (frf_tinyusb_pad.c). */
extern int frf_pad_order_port(uint16_t key),frf_pad_order_claim(uint16_t key);
extern void frf_pad_order_release(uint16_t key);
static uint16_t pad_key(const struct frf_xpad *p) { return (uint16_t)(p->addr|(p->kind==4u?((unsigned)p->receiver_slot+1u)<<8:0u)); }
/* R16 passive vendor-FF/00/FF probe. The R14 photo showed a 2404:0078
   vendor interface; this is NOT proof it belongs to the gamepad.
   Capture only its interrupt-IN bytes, with no guessed joystick mapping
   or arbitrary USB OUT messages. */
static volatile uint32_t vendor_raw_rx,vendor_raw_w0,vendor_raw_w1,vendor_raw_meta;
/* Physical Pi3 probe stages, deliberately distinct from controller mount:
 * 01=vendor iface seen, 02=no usable IN descriptor, 03=IN selected,
 * 04=HCD EP open failed, 05=driver bound, 06=set_config complete,
 * 07=USB IN submitted, 08=USB IN completed, 09=USB error.
 * A device having F:09 in R16 only proved (01), not any later stage. */
static volatile uint32_t probe_stage,probe_ep,probe_claims,probe_sub_ok;
static volatile uint32_t probe_sub_fail,probe_xfer_ok,probe_xfer_err;
static volatile uint32_t probe_last_error;
static void probe_note(unsigned stage,uint8_t addr,uint8_t itf,uint8_t kind)
{
    probe_stage=(stage<<24)|((uint32_t)addr<<16)|((uint32_t)itf<<8)|kind;
}
void frf_tinyusb_vendor_probe_snapshot(uint32_t out[7])
{
    if(!out) return;
    out[0]=probe_stage;
    out[1]=probe_ep;
    out[2]=probe_claims;
    out[3]=probe_sub_ok;
    out[4]=probe_sub_fail;
    out[5]=probe_xfer_ok;
    out[6]=probe_xfer_err;
}

uint32_t frf_tinyusb_xpad_raw_reports(void) { return vendor_raw_rx; }
uint32_t frf_tinyusb_xpad_raw_data0(void) { return vendor_raw_w0; }
uint32_t frf_tinyusb_xpad_raw_data1(void) { return vendor_raw_w1; }
uint32_t frf_tinyusb_xpad_raw_meta(void) { return vendor_raw_meta; }
static uint32_t raw4(const uint8_t *data,unsigned start,uint32_t len) {
    uint32_t v=0;
    for(unsigned i=0;i<4u && start+i<len;i++)
        v|=(uint32_t)data[start+i] << (24u-i*8u);
    return v;
}
extern void aga_virtual_joy_set(int port,uint16_t joydat,int fire);
extern void aga_virtual_pad_buttons(int port,uint32_t buttons);
extern uint32_t tusb_time_millis_api(void);
extern void kprintf(const char*,...);
extern void frf_post_native_usb_vendor_probe(uint32_t vidpid,uint32_t iface,uint32_t kind);
extern void frf_post_native_usb_device_event(uint32_t,uint32_t,uint32_t,uint32_t);
extern void frf_usb_packet_capture(uint8_t,uint8_t,uint8_t,const uint8_t*,uint16_t);

uint32_t frf_tinyusb_xpad_count(void) {
    uint32_t count=0;
    for(unsigned i=0;i<FRF_XPAD_MAX;i++) {
        const struct frf_xpad *p=&xpads[i];
        if(!p->addr || p->kind==3u) continue;
        /* Xbox 360 receiver has four USB interfaces even with no pad
         * paired. OSD count must reflect CONNECTED controllers, not
         * unoccupied receiver slots. */
        if(p->kind!=4u || p->receiver_connected) ++count;
    }
    return count;
}
uint32_t frf_tinyusb_xpad_packets(void) { return xpad_packets; }
uint32_t frf_tinyusb_xpad_errors(void) { return xpad_errors; }

static struct frf_xpad *find(uint8_t addr) {
    for(unsigned i=0;i<FRF_XPAD_MAX;i++) if(xpads[i].addr==addr) return &xpads[i];
    return 0;
}
static struct frf_xpad *find_interface(uint8_t addr,uint8_t itf) {
    for(unsigned i=0;i<FRF_XPAD_MAX;i++)
        if(xpads[i].addr==addr && xpads[i].itf==itf) return &xpads[i];
    return 0;
}
static struct frf_xpad *find_endpoint(uint8_t addr,uint8_t ep) {
    for(unsigned i=0;i<FRF_XPAD_MAX;i++)
        if(xpads[i].addr==addr &&
           (xpads[i].ep_in==ep || (xpads[i].ep_out && xpads[i].ep_out==ep)))
           return &xpads[i];
    return 0;
}
static unsigned receiver_slots(uint8_t addr) {
    unsigned n=0;
    for(unsigned i=0;i<FRF_XPAD_MAX;i++)
        if(xpads[i].addr==addr && xpads[i].kind==4u) ++n;
    return n;
}
static struct frf_xpad *free_slot(void) {
    for(unsigned i=0;i<FRF_XPAD_MAX;i++) if(!xpads[i].addr) return &xpads[i];
    return 0;
}
static int is_gamepad_vendor(uint16_t vid) {
    return vid==0x045eu || vid==0x146bu || vid==0x2dc8u;
}
int frf_xpad_interface_kind(uint16_t vid,uint16_t pid,
                            uint8_t itf,uint8_t cls,uint8_t sub,uint8_t proto)
{
    (void)pid;
    if(cls!=0xffu) return 0;
    if(sub==0x5du && proto==0x01u) return 1; /* Xbox 360 wired XInput */
    if(sub==0x5du && proto==0x81u) return 4; /* Xbox 360 wireless receiver */
    /* Receiver headset interface FF/5D/82 must NOT be claimed. */
    if(sub==0x47u && proto==0xd0u && itf==0u &&
       is_gamepad_vendor(vid)) return 2; /* Xbox One GIP */
    /* 2404:0078 FF/00/FF was observed on Pi3 in R14, but the
       device owner is uncertain. Do not classify as a gamepad:
       claim the interrupt-IN endpoint for read-only telemetry only. */
    if(vid==0x2404u && pid==0x0078u && sub==0u && proto==0xffu)
        return 3;
    return 0;
}
static int16_t le_s16(const uint8_t *b) {
    return (int16_t)((uint16_t)b[0]|((uint16_t)b[1]<<8));
}
static uint16_t dec_joy; static uint32_t dec_buttons;
static void publish_joy(int x,int y,int up,int down,int left,int right,int fire)
{
    left  |= x < -10000;
    right |= x >  10000;
    up    |= y < -10000;
    down  |= y >  10000;
    if(left&&right) left=right=0;
    if(up&&down) up=down=0;
    const uint16_t joy=(uint16_t)
       ((left?0x0200u:0u)|(((left!=0)^(up!=0))?0x0100u:0u)|
        (right?0x0002u:0u)|(((right!=0)^(down!=0))?0x0001u:0u));
    dec_joy=joy; if(fire)dec_buttons|=1u;
}
int frf_xpad_decode_report(int kind,const uint8_t *b,uint16_t len)
{
    if(!b) return 0;
    int dp=0,x=0,y=0,fire=0;
    dec_buttons=0;
    if(kind==1 || kind==4) {
        frf_xpad_360_buttons pad;
        if(!frf_xpad_360_unpack(kind==4,b,len,&pad)) return 0;
        dp=pad.dpad;x=pad.x;y=-(int)pad.y;
        /* A is fire1, B fire2, X fire3; Y is NOT another fire1. */
        fire=(pad.face&0x10u)!=0u;
        dec_buttons=((uint32_t)(fire!=0) |
                              ((pad.face&0x20u)?2u:0u) |
                              ((pad.face&0x40u)?4u:0u) |
                              ((pad.face&0x80u)?8u:0u));
    } else if(kind==2) {
        if(len<18u || b[0]!=0x20u) return 0;
        dp=b[5]&0x0fu;
        x=le_s16(b+10);y=-(int)le_s16(b+12);
        fire=(b[4]&0x10u)!=0u || (b[5]&0x30u)!=0u;              /* A or a shoulder; B fire 2, X fire 3 */
        dec_buttons=((b[4]&0x20u)?2u:0u)|((b[4]&0x40u)?4u:0u)|((b[4]&0x80u)?8u:0u);
    } else return 0;
    publish_joy(x,y,(dp&1)!=0,(dp&2)!=0,(dp&4)!=0,(dp&8)!=0,fire);
    return 1;
}
/* Publish a decoded report on whichever port this pad owns. The joystick map (/emu68/joystick) stays HID only. */
static void pad_show(struct frf_xpad *p,int claim)
{
    const int port=claim?frf_pad_order_claim(pad_key(p)):frf_pad_order_port(pad_key(p));
    if(port<0 || !p->shown)return;
    aga_virtual_joy_set(port,p->joy,(p->buttons&1u)!=0u);
    aga_virtual_pad_buttons(port,p->buttons);
}
static int pad_input(struct frf_xpad *p,const uint8_t *b,uint16_t len)
{
    if(!frf_xpad_decode_report(p->kind,b,len))return 0;
    p->joy=dec_joy; p->buttons=dec_buttons; p->shown=1; pad_show(p,1);
    return 1;
}
void frf_xpad_republish(void)
{
    for(unsigned i=0;i<FRF_XPAD_MAX;i++)if(xpads[i].addr)pad_show(&xpads[i],0);
}
static bool driver_init(void) {
    memset(xpads,0,sizeof(xpads));
    return true;
}
static bool driver_deinit(void) { return true; }
static uint16_t driver_open(uint8_t rhport,uint8_t addr,
                            const tusb_desc_interface_t *itf,uint16_t remaining)
{
    (void)rhport;
    uint16_t vid=0,pid=0;
    if(!tuh_vid_pid_get(addr,&vid,&pid)) return 0;
    int kind=frf_xpad_interface_kind(vid,pid,itf->bInterfaceNumber,
         itf->bInterfaceClass,itf->bInterfaceSubClass,itf->bInterfaceProtocol);
    if(itf->bInterfaceClass==0xffu) {
       const uint32_t classif=((uint32_t)itf->bInterfaceClass<<24) |
         ((uint32_t)itf->bInterfaceSubClass<<16)|
         ((uint32_t)itf->bInterfaceProtocol<<8)|itf->bInterfaceNumber;
       frf_post_native_usb_vendor_probe(((uint32_t)vid<<16)|pid,classif,(uint32_t)kind);
       frf_post_native_usb_device_event(addr,((uint32_t)vid<<16)|pid,classif,4u);
    }
    if(kind==3u) {
        ++probe_claims;
        probe_note(1u,addr,itf->bInterfaceNumber,(uint8_t)kind);
    }
    /* Receiver advertises four distinct FF/5D/81 interfaces on ONE
     * USB address. Claim each so a queued read keeps every slot alive.
     * Existing wired/GIP path still claims only one interface/device. */
    if(!kind || find_interface(addr,itf->bInterfaceNumber) ||
       (kind!=4u && find(addr))) return 0;
    if(kind==4u && receiver_slots(addr)>=4u) return 0;
    struct frf_xpad *p=free_slot();
    if(!p) return 0;
    uint16_t consumed=itf->bLength;
    if(consumed<sizeof(*itf) || consumed>remaining) return 0;
    uint8_t ep_in=0,ep_out=0;uint16_t ep_size=0,ep_xfer_type=0;
    const tusb_desc_endpoint_t *epin_desc=0,*epout_desc=0;
    const uint8_t *cursor=(const uint8_t*)itf+consumed;
    while((uint32_t)consumed+2u<=remaining) {
        const uint8_t blen=cursor[0],dtype=cursor[1];
        if(blen<2 || (uint32_t)consumed+blen>remaining || dtype==TUSB_DESC_INTERFACE)
            break;
        if(dtype==TUSB_DESC_ENDPOINT && blen>=sizeof(tusb_desc_endpoint_t)) {
            const tusb_desc_endpoint_t *ep=(const tusb_desc_endpoint_t*)cursor;
            /* USB bmAttributes bits 1:0 define transfer type.
             * Read the actual on-wire byte, not a compiler bitfield. */
            const uint8_t xtype=((const uint8_t*)ep)[3]&3u;
            const uint16_t mps=tu_edpt_packet_size(ep);
            if(kind==3u)
                probe_ep=((uint32_t)ep->bEndpointAddress<<24)|
                         ((uint32_t)xtype<<16)|mps;
            const int input_supported =
                xtype==TUSB_XFER_INTERRUPT ||
                (kind==3u && xtype==TUSB_XFER_BULK);
            if((ep->bEndpointAddress&0x80u) && !ep_in &&
               input_supported && mps>0u && mps<=64u) {
                ep_in=ep->bEndpointAddress;ep_size=mps;
                ep_xfer_type=xtype;
                epin_desc=ep;
                if(kind==3u) {
                    probe_note(3u,addr,itf->bInterfaceNumber,(uint8_t)kind);
                    probe_ep=((uint32_t)ep->bEndpointAddress<<24)|
                             ((uint32_t)xtype<<16)|mps;
                }
            } else if(!(ep->bEndpointAddress&0x80u) && !ep_out &&
                      xtype==TUSB_XFER_INTERRUPT &&
                      mps>0u && mps<=64u) {
                ep_out=ep->bEndpointAddress;
                epout_desc=ep;
            }
        }
        cursor+=blen;consumed+=blen;
    }
    if(kind==4u && (find_endpoint(addr,ep_in) ||
       (ep_out && find_endpoint(addr,ep_out)))) return 0;
    if(!epin_desc || (kind==2 && !epout_desc)) {
        if(kind==3u)
            probe_note(2u,addr,itf->bInterfaceNumber,(uint8_t)kind);
        return 0;
    }
    /* Check the COMPLETE interface before opening any endpoint. If
     * GIP lacks OUT, don't leak an already-allocated IN HCD channel. */
    if(!tuh_edpt_open(addr,epin_desc)) {
        if(kind==3u)
            probe_note(4u,addr,itf->bInterfaceNumber,(uint8_t)kind);
        return 0;
    }
    if(epout_desc && !tuh_edpt_open(addr,epout_desc)) {
        (void)tuh_edpt_close(addr,ep_in);
        return 0;
    }
    memset(p,0,sizeof(*p));
    p->addr=addr;p->itf=itf->bInterfaceNumber;p->ep_in=ep_in;
    p->ep_out=ep_out;p->ep_size=ep_size;
    p->kind=(uint8_t)kind;p->vid=vid;p->pid=pid;
    p->ep_xfer_type=(uint8_t)ep_xfer_type;
    if(kind==4u) p->receiver_slot=(uint8_t)receiver_slots(addr)-1u;
    if(kind==3u)
        probe_note(5u,addr,p->itf,(uint8_t)kind);
    kprintf("[FRF-XPAD] vendor pad USB %04x:%04x kind=%u dev=%u itf=%u IN=%02x OUT=%02x\n",
            vid,pid,(unsigned)kind,addr,p->itf,ep_in,ep_out);
    return consumed;
}
static bool driver_set_config(uint8_t addr,uint8_t itf)
{
    struct frf_xpad *p=find_interface(addr,itf);
    if(!p) return false;
    p->configured=1;
    p->send_init=(p->kind==2 || p->kind==4);
    p->receiver_next_poll=tusb_time_millis_api()+2000u;
    if(p->kind==3u) probe_note(6u,addr,itf,3u);
    usbh_driver_set_config_complete(addr,itf);
    return true;
}
static bool driver_xfer_cb(uint8_t addr,uint8_t ep,xfer_result_t result,uint32_t count)
{
    struct frf_xpad *p=find_endpoint(addr,ep);
    if(!p) return false;
    /* Independent USB endpoints: an unresponsive receiver OUT packet
     * must never suppress already-queued gameplay IN reports. */
    if(ep==p->ep_in) p->in_flight=0;
    if(ep==p->ep_out) p->out_flight=0;
    if(result==XFER_RESULT_SUCCESS) {
        if(ep==p->ep_in) {
            ++p->packets;++xpad_packets;
            if(p->kind==3u && count<=sizeof(p->report)) {
                frf_usb_packet_capture(2u,addr,p->ep_in,p->report,(uint16_t)count);
                ++probe_xfer_ok;
                probe_note(8u,addr,p->itf,3u);
                ++vendor_raw_rx;
                vendor_raw_meta=((uint32_t)p->addr<<24) |
                    ((uint32_t)count<<16) | (count?p->report[0]:0u);
                vendor_raw_w0=raw4(p->report,0u,count);
                vendor_raw_w1=raw4(p->report,4u,count);
            } else if(p->kind==4u && count<=sizeof(p->report)) {
                /* 08/80 = join, 08/00 = leave. Validate complete 00/13
                 * gameplay frames before caching or publishing them. */
                int active=0;
                if(frf_xpad_360_receiver_presence(p->report,
                     (uint16_t)count,&active)) {
                    if(active && !p->receiver_connected && p->ep_out)
                        p->send_init=2u;
                    p->receiver_connected=(uint8_t)active;
                    if(!active) {
                        p->receiver_led=0u;
                        p->shown=0u;
                        frf_pad_order_release(pad_key(p));
                    }
                } else if(pad_input(p,p->report,(uint16_t)count)) {
                    if(!p->receiver_connected && p->ep_out)
                        p->send_init=2u;
                    p->receiver_connected=1u;
                    ++p->decode;
                }
            } else if(count<=sizeof(p->report) &&
                      pad_input(p,p->report,(uint16_t)count))
                ++p->decode;
        } else if(ep==p->ep_out && p->kind==2) {
            ++p->init_step;
            /* Xbox One handshake runs in order, as completed USB OUT
             * transfers; never queue two OUT packets simultaneously. */
            unsigned steps=(p->vid==0x045eu && p->pid==0x02eau)?4u:3u;
            if(p->init_step<steps) p->send_init=1;
        }
    } else {
        ++p->errors;++xpad_errors;
        if(p->kind==3u) {
            ++probe_xfer_err;
            probe_last_error=(uint32_t)result;
            probe_note(9u,addr,p->itf,3u);
        }
        if(ep==p->ep_out) p->send_init=0; /* recover by polling input */
    }
    /* Retry from CPU1 poll, not synchronously from a failed IRQ callback. */
    return true;
}
static void driver_close(uint8_t addr)
{
    for(unsigned i=0;i<FRF_XPAD_MAX;i++) {
        struct frf_xpad *p=&xpads[i];
        if(p->addr!=addr) continue;
        const uint16_t key=pad_key(p);
        memset(p,0,sizeof(*p));
        frf_pad_order_release(key);
    }
}
/* frf_usb_lend.c: a pad of the ROM's driver while AmigaOS stands still */
void frf_xpad_lend_open(uint8_t addr,uint8_t itf,int kind,uint8_t slot,uint16_t vid,uint16_t pid)
{
    struct frf_xpad *p=free_slot();
    if(!p || find_interface(addr,itf))return;
    memset(p,0,sizeof(*p));
    p->addr=addr; p->itf=itf; p->kind=(uint8_t)kind; p->receiver_slot=slot; p->vid=vid; p->pid=pid;
}
void frf_xpad_lend_report(uint8_t addr,uint8_t itf,const uint8_t *b,uint16_t len)
{
    struct frf_xpad *p=find_interface(addr,itf); int active=0;
    if(!p)return;
    if(p->kind==4u && frf_xpad_360_receiver_presence(b,len,&active)){
        p->receiver_connected=(uint8_t)active;
        if(!active){ p->shown=0u; frf_pad_order_release(pad_key(p)); }
    }else if(pad_input(p,b,len) && p->kind==4u)p->receiver_connected=1u;
}
void frf_xpad_lend_close(uint8_t addr){ if(addr)driver_close(addr); }
extern bool frf_ua_init(void),frf_ua_deinit(void);
extern uint16_t frf_ua_open(uint8_t,uint8_t,const tusb_desc_interface_t*,uint16_t);
extern bool frf_ua_set_config(uint8_t,uint8_t);
extern bool frf_ua_xfer(uint8_t,uint8_t,xfer_result_t,uint32_t);
extern void frf_ua_close(uint8_t);
#ifdef FRF_PI3_LAN9514_PROBE
extern bool frf_lan95_init(void),frf_lan95_deinit(void);
extern uint16_t frf_lan95_open(uint8_t,uint8_t,const tusb_desc_interface_t*,uint16_t);
extern bool frf_lan95_set_config(uint8_t,uint8_t);
extern bool frf_lan95_xfer(uint8_t,uint8_t,xfer_result_t,uint32_t);
extern void frf_lan95_close(uint8_t);
#endif
static const usbh_class_driver_t drivers[]={
    {"FRF-XINPUT",driver_init,driver_deinit,driver_open,
     driver_set_config,driver_xfer_cb,driver_close},
    {"UA700-Advanced-MIDI",frf_ua_init,frf_ua_deinit,frf_ua_open,
     frf_ua_set_config,frf_ua_xfer,frf_ua_close}
#ifdef FRF_PI3_LAN9514_PROBE
    ,{"FRF-LAN9514",frf_lan95_init,frf_lan95_deinit,frf_lan95_open,
      frf_lan95_set_config,frf_lan95_xfer,frf_lan95_close}
#endif
};
const usbh_class_driver_t* usbh_app_driver_get_cb(uint8_t *count)
{
    if(count) *count=(uint8_t)(sizeof drivers/sizeof drivers[0]);
    return drivers;
}
void frf_tinyusb_xpad_task(void)
{
    for(unsigned i=0;i<FRF_XPAD_MAX;i++) {
        struct frf_xpad *p=&xpads[i];
        if(!p->addr || !p->configured) continue;
        /* Poll the receiver independently of the optional command/LED OUT.
         * Both endpoint buffers are distinct and TinyUSB arbitrates USB HCD. */
        if(!p->in_flight && !usbh_edpt_busy(p->addr,p->ep_in)) {
            const bool queued=usbh_edpt_xfer(p->addr,p->ep_in,p->report,p->ep_size);
            p->in_flight=queued;
            if(p->kind==3u) {
                if(queued){++probe_sub_ok;probe_note(7u,p->addr,p->itf,3u);}
                else ++probe_sub_fail;
            }
        }
        if(p->kind==4u && p->ep_out &&
           (int32_t)(tusb_time_millis_api()-p->receiver_next_poll)>=0) {
            /* As in AGA-STORM 1.125: querying each active receiver
             * interface every 2 seconds keeps clone receiver slots
             * connected, including secondary controller slots. */
            if(!p->send_init) p->send_init=1u;
            p->receiver_next_poll=tusb_time_millis_api()+2000u;
        }
        if(p->kind==4u && p->send_init && p->ep_out && !p->out_flight) {
            static const uint8_t inquire[12]={0x08,0x00,0x0f,0xc0};
            uint8_t led[12]={0x00,0x00,0x08,0x46};
            unsigned len=12u;
            if(p->send_init==2u) {
                led[3]=(uint8_t)(0x46u+p->receiver_slot);
                memcpy(p->tx,led,len);
                p->receiver_led=1u;
            } else memcpy(p->tx,inquire,len);
            p->send_init=0;
            p->out_flight=usbh_edpt_xfer(p->addr,p->ep_out,p->tx,len);
            if(!p->out_flight) {p->send_init=1u;++p->errors;}
        } else if(p->send_init && p->ep_out && !p->out_flight) {
            static const uint8_t power[5]={5,0x20,0,1,0};
            static const uint8_t xbox_one_s[5]={5,0x20,1,0x0f,6};
            static const uint8_t led[7]={0x0a,0x20,2,3,0,1,0x14};
            static const uint8_t auth[6]={6,0x20,3,2,1,0};
            int s=(int)p->init_step;
            if(!(p->vid==0x045eu && p->pid==0x02eau) && s>=1) ++s;
            const uint8_t *src=s==0?power:s==1?xbox_one_s:s==2?led:auth;
            const unsigned len=s==2?7u:s==3?6u:5u;
            memcpy(p->tx,src,len);
            p->send_init=0;
            p->out_flight=usbh_edpt_xfer(p->addr,p->ep_out,p->tx,len);
            if(!p->out_flight) {p->send_init=1; ++p->errors;}
        }
    }
}
