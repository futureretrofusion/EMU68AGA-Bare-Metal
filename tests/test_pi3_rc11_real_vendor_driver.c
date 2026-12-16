/* Host-side TinyUSB class-driver harness for the real Pi3 vendor XInput
 * module. Mocks HCD I/O only; asserts four FF/5D/81 interfaces, recurring
 * receiver IN queues, first-slot gameplay, no mouse-port writes and
 * hot-unplug cleanup. No Raspberry Pi hardware emulation claimed. */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include "tusb.h"
#include "host/usbh_pvt.h"
extern const usbh_class_driver_t *usbh_app_driver_get_cb(uint8_t *);
extern uint32_t frf_tinyusb_xpad_count(void);
extern void frf_tinyusb_xpad_task(void);
extern int frf_xpad_interface_kind(uint16_t,uint16_t,uint8_t,uint8_t,uint8_t,uint8_t);
static uint32_t now_ms=100,joy_calls[2],pad_calls[2],joy_values[2],button_values[2];
static struct { uint8_t *buf;uint16_t n;uint32_t submits; } submitted[256];
static uint32_t config_completes;
void kprintf(const char *f,...){(void)f;}
void frf_post_native_usb_vendor_probe(uint32_t a,uint32_t b,uint32_t c)
 {(void)a;(void)b;(void)c;}
void frf_post_native_usb_device_event(uint32_t a,uint32_t b,uint32_t c,uint32_t d)
 {(void)a;(void)b;(void)c;(void)d;}
void frf_usb_packet_capture(uint8_t a,uint8_t b,uint8_t c,const uint8_t *d,uint16_t n)
 {(void)a;(void)b;(void)c;(void)d;(void)n;}
void aga_virtual_joy_set(int port,uint16_t joy,int fire) {
 assert(port>=0&&port<2);++joy_calls[port];joy_values[port]=(uint32_t)joy | ((uint32_t)(fire!=0)<<16);
}
void aga_virtual_pad_buttons(int port,uint32_t buttons) {
 assert(port>=0&&port<2);++pad_calls[port];button_values[port]=buttons;
}
uint32_t tusb_time_millis_api(void){return now_ms;}
bool tuh_vid_pid_get(uint8_t addr,uint16_t *vid,uint16_t *pid){
 assert(addr==4u);*vid=0x045eu;*pid=0x0719u;return true;
}
bool tuh_edpt_open(uint8_t addr,const tusb_desc_endpoint_t *ep){
 assert(addr==4);assert(ep->bEndpointAddress);return true;
}
bool tuh_edpt_close(uint8_t addr,uint8_t ep) {(void)addr;(void)ep;return true;}
void usbh_driver_set_config_complete(uint8_t addr,uint8_t itf){
 assert(addr==4);assert(itf<8);++config_completes;
}
bool usbh_edpt_busy(uint8_t addr,uint8_t ep){(void)addr;(void)ep;return false;}
bool usbh_edpt_xfer_with_callback(uint8_t addr,uint8_t ep,uint8_t *buf,
 uint16_t n,tuh_xfer_cb_t cb,uintptr_t u){
 assert(addr==4);assert(n==12u||n==32u);assert(cb==NULL);assert(u==0);
 submitted[ep].buf=buf;submitted[ep].n=n;++submitted[ep].submits;return true;
}
bool frf_ua_init(void){return true;}bool frf_ua_deinit(void){return true;}
uint16_t frf_ua_open(uint8_t a,uint8_t b,const tusb_desc_interface_t*c,uint16_t d)
 {(void)a;(void)b;(void)c;(void)d;return 0;}
bool frf_ua_set_config(uint8_t a,uint8_t b){(void)a;(void)b;return true;}
bool frf_ua_xfer(uint8_t a,uint8_t b,xfer_result_t c,uint32_t d)
 {(void)a;(void)b;(void)c;(void)d;return true;}
void frf_ua_close(uint8_t a){(void)a;}
int main(void){
 uint8_t count=0;
 const usbh_class_driver_t *drivers=usbh_app_driver_get_cb(&count);
 assert(count==2 && drivers);
 assert(frf_xpad_interface_kind(0x045e,0x0719,0,0xff,0x5d,0x81)==4);
 assert(frf_xpad_interface_kind(0x045e,0x028e,0,0xff,0x5d,0x01)==1);
 assert(frf_xpad_interface_kind(0x045e,0x0719,0,0xff,0x5d,0x82)==0);
 assert(frf_xpad_interface_kind(0x045e,0x0719,0,0x03,0x5d,0x81)==0);
 assert(drivers[0].init());
 for(unsigned k=0;k<4;k++){
   uint8_t desc[23]={9,4,(uint8_t)(k*2),0,2,0xff,0x5d,0x81,0,
                     7,5,(uint8_t)(0x81u+k),3,32,0,8,
                     7,5,(uint8_t)(0x01u+k),3,32,0,8};
   assert(drivers[0].open(0,4,(const tusb_desc_interface_t*)desc,sizeof desc)==23);
   assert(drivers[0].set_config(4,(uint8_t)(k*2)));
 }
 assert(config_completes==4);
 assert(frf_tinyusb_xpad_count()==0); /* four empty receiver slots */
 frf_tinyusb_xpad_task();
 for(int k=0;k<4;k++){
  uint8_t ep=(uint8_t)(1+k);
  assert(submitted[ep].n==12);
  assert(submitted[ep].buf[0]==8 && submitted[ep].buf[2]==0x0f &&
         submitted[ep].buf[3]==0xc0);
  assert(drivers[0].xfer_cb(4,ep,XFER_RESULT_SUCCESS,12));
 }
 frf_tinyusb_xpad_task();
 for(int k=0;k<4;k++)assert(submitted[0x81+k].n==32);
 /* First receiver slot input controller joins. */
 uint8_t *p=submitted[0x81].buf;
 memset(p,0,32);p[0]=8;p[1]=0x80;
 assert(drivers[0].xfer_cb(4,0x81,XFER_RESULT_SUCCESS,32));
 assert(frf_tinyusb_xpad_count()==1);
 frf_tinyusb_xpad_task();
 assert(submitted[1].buf[0]==0 && submitted[1].buf[2]==8 &&
        submitted[1].buf[3]==0x46);
 assert(drivers[0].xfer_cb(4,1,XFER_RESULT_SUCCESS,12));
 frf_tinyusb_xpad_task();
 p=submitted[0x81].buf;
 memset(p,0,32);
 p[0]=0;p[1]=1;p[3]=0xf0;p[4]=0;p[5]=0x13;
 p[6]=1; /* up */
 p[7]=0x30; /* A + B, not Y */
 p[10]=0x10;p[11]=0x27; /* +10000 left X */
 p[12]=0xf0;p[13]=0xd8; /* -10000 left Y */
 assert(drivers[0].xfer_cb(4,0x81,XFER_RESULT_SUCCESS,32));
 assert(joy_calls[1]>0 && pad_calls[1]>0 && button_values[1]==3);
 assert(joy_calls[0]==0 && pad_calls[0]==0);
 /* Secondary receiver slot must remain polled without stealing the mouse. */
 memset(submitted[0x82].buf,0,32);
 submitted[0x82].buf[0]=0;submitted[0x82].buf[1]=1;
 submitted[0x82].buf[5]=0x13;submitted[0x82].buf[7]=0xf0;
 const uint32_t before=joy_calls[1];
 assert(drivers[0].xfer_cb(4,0x82,XFER_RESULT_SUCCESS,32));
 assert(frf_tinyusb_xpad_count()==2);
 assert(joy_calls[1]==before && joy_calls[0]==0);
 /* RC12: joystick-port-1 stays owned by slot 0 while both are live.
  * When it disconnects, slot 1's cached XInput frame takes over.
  * The Amiga mouse on port 0 remains untouched. */
 frf_tinyusb_xpad_task();
 p=submitted[0x81].buf;
 memset(p,0,32);p[0]=8;p[1]=0; /* slot 0 leaves */
 const uint32_t before_handoff=joy_calls[1];
 assert(drivers[0].xfer_cb(4,0x81,XFER_RESULT_SUCCESS,32));
 assert(frf_tinyusb_xpad_count()==1);
 assert(joy_calls[1]>before_handoff && button_values[1]==15);
 assert(joy_calls[0]==0 && pad_calls[0]==0);
 /* Slot 0 returns, but does not steal the current live owner. */
 frf_tinyusb_xpad_task();
 p=submitted[0x81].buf;
 memset(p,0,32);p[0]=8;p[1]=0x80;
 assert(drivers[0].xfer_cb(4,0x81,XFER_RESULT_SUCCESS,32));
 assert(frf_tinyusb_xpad_count()==2);
 assert(button_values[1]==15);
 /* Drop slot 1: slot 0 has no recent report, so held buttons clear. */
 frf_tinyusb_xpad_task();
 p=submitted[0x82].buf;
 memset(p,0,32);p[0]=8;p[1]=0;
 assert(drivers[0].xfer_cb(4,0x82,XFER_RESULT_SUCCESS,32));
 assert(frf_tinyusb_xpad_count()==1);
 assert(button_values[1]==0 && joy_values[1]==0);
 assert(joy_calls[0]==0 && pad_calls[0]==0);
 drivers[0].close(4);
 assert(frf_tinyusb_xpad_count()==0);
 assert(button_values[1]==0 && joy_values[1]==0 && joy_calls[0]==0);
 puts("PASS real Pi3 TinyUSB X360 driver: 4 interfaces, 4 polling IN,"
      " 4 inquiry OUT, sticky slot ownership, fallback, mouse-safe, unplug clear");
 return 0;
}
