#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../machine/Emu68/src/frf_usb/frf_pi4_mouse_bridge.h"
static const uint8_t optical_3825[66]={
    0x05u, 0x01u, 0x09u, 0x02u, 0xa1u, 0x01u, 0x85u, 0x01u, 0x09u, 0x01u, 0xa1u, 0x00u,
    0x05u, 0x09u, 0x19u, 0x01u, 0x29u, 0x03u, 0x15u, 0x00u, 0x25u, 0x01u, 0x95u, 0x03u,
    0x75u, 0x01u, 0x81u, 0x02u, 0x95u, 0x01u, 0x75u, 0x05u, 0x81u, 0x01u, 0x05u, 0x01u,
    0x09u, 0x30u, 0x09u, 0x31u, 0x16u, 0x00u, 0xf8u, 0x26u, 0xffu, 0x07u, 0x75u, 0x0cu,
    0x95u, 0x02u, 0x81u, 0x06u, 0x09u, 0x38u, 0x15u, 0x81u, 0x25u, 0x7fu, 0x75u, 0x08u,
    0x95u, 0x01u, 0x81u, 0x06u, 0xc0u, 0xc0u
};

int main(void) {
 /* Device descriptor wire bytes: zero VID with nonzero PID must survive. */
 const uint8_t dev[]={18,1,0,2,0,0,0,8,0,0,0x25,0x38,0,1,1,2,0,1};
 uint16_t vid=0xffff,pid=0;
 assert(frf_mouse_device_identity(dev,sizeof dev,&vid,&pid));
 assert(vid==0 && pid==0x3825);
 assert(!frf_mouse_device_identity(dev,17,&vid,&pid));
 struct R144MouseLayout m={0};
 uint8_t n[4]={0},bad[66];
 assert(!frf_native_usb_mouse_3825_report_ready_for(&m,0x03f0,0x4d41,optical_3825,66));
 assert(!frf_native_usb_mouse_3825_report_ready_for(&m,0,0x3825,optical_3825,65));
 memcpy(bad,optical_3825,66);bad[47]^=1;
 assert(!frf_native_usb_mouse_3825_report_ready_for(&m,0,0x3825,bad,66));
 assert(frf_native_usb_mouse_3825_report_ready_for(&m,vid,pid,optical_3825,66));
 const uint8_t packed[]={1,3,0x19,0x30,0xff,1};
 assert(frf_native_usb_mouse_decode_for(&m,packed,6,n));
 assert(n[0]==3 && (int8_t)n[1]==25 && (int8_t)n[2]==-13 && n[3]==1);
 assert(frf_wheel_key((int8_t)n[3])==0x7b);
 assert(!frf_native_usb_mouse_decode_for(&m,packed,5,n));
 const uint8_t wrongid[]={2,0,0,0,0,0};
 assert(!frf_native_usb_mouse_decode_for(&m,wrongid,6,n));
 const uint8_t yonly[]={1,0,0,0x50,0,0xff};
 assert(frf_native_usb_mouse_decode_for(&m,yonly,6,n));
 assert(n[0]==0 && n[1]==0 && n[2]==5 && frf_wheel_key((int8_t)n[3])==0x7a);
 const uint8_t right[]={1,2,0,0,0,0};
 assert(frf_native_usb_mouse_decode_for(&m,right,6,n)&&n[0]==2&&n[1]==0&&n[2]==0);
 assert(!frf_mouse_passive_layout(&m));
 const uint8_t standard[]={0x05,1,0x09,2,0xa1,1,0x09,1,0xa1,0,
 0x05,9,0x19,1,0x29,3,0x15,0,0x25,1,0x75,1,0x95,3,0x81,2,
 0x75,5,0x95,1,0x81,1,0x05,1,0x09,0x30,0x09,0x31,0x09,0x38,
 0x15,0x81,0x25,0x7f,0x75,8,0x95,3,0x81,6,0xc0,0xc0};
 assert(frf_native_usb_mouse_set_descriptor_for(&m,standard,sizeof standard));
 assert(frf_mouse_passive_layout(&m));
 puts("PASS RC21: zero VID cached descriptor identity, actual Pi4 R146 descriptor guard, packed X/Y/buttons, wheel direction, truncation, passive layout");
}
