#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../machine/Emu68/src/frf_usb/frf_pi4_mouse_bridge.h"
int main(void){
 const uint8_t d[]={5,1,9,2,0xa1,1,9,1,0xa1,0,
 5,9,0x19,1,0x29,3,0x15,0,0x25,1,0x75,1,0x95,3,0x81,2,
 0x75,5,0x95,1,0x81,1,5,1,9,0x30,9,0x31,9,0x38,
 0x15,0x81,0x25,0x7f,0x75,8,0x95,3,0x81,6,0xc0,0xc0};
 struct R144MouseLayout m={0};
 uint8_t n[4],abs[sizeof d];
 const uint8_t up[]={0,0,0,1},down[]={2,0,0,255},xy[]={1,12,253,0};
 assert(frf_mouse_report_ready(&m,d,sizeof d));
 assert(frf_mouse_boot_wheel(&m,up,4)==1);
 assert(frf_mouse_boot_wheel(&m,down,4)==-1);
 assert(frf_mouse_boot_wheel(&m,xy,3)==0);
 assert(frf_mouse_boot_wheel(0,up,4)==1);
 assert(frf_native_usb_mouse_decode_for(&m,xy,4,n));
 assert(n[0]==1 && n[1]==12 && n[2]==253 && n[3]==0);
 assert(!frf_native_usb_mouse_decode_for(&m,xy,3,n));
 memcpy(abs,d,sizeof d);abs[sizeof d-3]=2;
 assert(!frf_mouse_report_ready(&m,abs,sizeof abs));
 uint8_t id[sizeof d+2];
 memcpy(id,d,6);id[6]=0x85;id[7]=1;memcpy(id+8,d+6,sizeof d-6);
 assert(frf_mouse_report_ready(&m,id,sizeof id));
 const uint8_t r[]={1,2,0,0,255},shortid[]={1,2,0,255};
 assert(frf_native_usb_mouse_decode_for(&m,r,5,n)&&n[0]==2&&n[3]==255);
 assert(!frf_native_usb_mouse_decode_for(&m,shortid,4,n));
 assert(frf_mouse_boot_wheel(&m,shortid,4)==0);
 puts("PASS RC22: generic relative wheel, report ID, boot 4B, 3B guard, absolute rejection and movement preservation");
}
