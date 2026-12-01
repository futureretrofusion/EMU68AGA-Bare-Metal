#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../machine/Emu68/src/frf_usb/frf_usb_mouse_layout.h"
static const uint8_t optical_3825[66]={
    0x05u, 0x01u, 0x09u, 0x02u, 0xa1u, 0x01u, 0x85u, 0x01u, 0x09u, 0x01u, 0xa1u, 0x00u,
    0x05u, 0x09u, 0x19u, 0x01u, 0x29u, 0x03u, 0x15u, 0x00u, 0x25u, 0x01u, 0x95u, 0x03u,
    0x75u, 0x01u, 0x81u, 0x02u, 0x95u, 0x01u, 0x75u, 0x05u, 0x81u, 0x01u, 0x05u, 0x01u,
    0x09u, 0x30u, 0x09u, 0x31u, 0x16u, 0x00u, 0xf8u, 0x26u, 0xffu, 0x07u, 0x75u, 0x0cu,
    0x95u, 0x02u, 0x81u, 0x06u, 0x09u, 0x38u, 0x15u, 0x81u, 0x25u, 0x7fu, 0x75u, 0x08u,
    0x95u, 0x01u, 0x81u, 0x06u, 0xc0u, 0xc0u
};

int main(void){
 struct R144MouseLayout m={0};
 uint8_t n[4]={0}, changed[66];
 assert(frf_mouse_layout_report_ok(&m,0,0x3825,optical_3825,66));
 const uint8_t packed[]={1,3,0x19,0x30,0xff,1};
 assert(frf_mouse_decode(&m,1,packed,6,n));
 assert(n[0]==3 && (int8_t)n[1]==25 && (int8_t)n[2]==-13 && n[3]==1);
 assert(!frf_mouse_decode(&m,1,packed,5,n));
 const uint8_t bad[]={2,3,0x19,0x30,0xff,1};
 assert(!frf_mouse_decode(&m,1,bad,6,n));
 const uint8_t boot[]={1,7,0xfc};
 assert(frf_mouse_decode(&m,0,boot,3,n));
 assert(n[0]==1 && n[1]==7 && (int8_t)n[2]==-4 && n[3]==0);
 const uint8_t release[]={0,0,0,0};
 assert(frf_mouse_decode(&m,0,release,4,n)&&n[0]==0);
 assert(frf_mouse_decode(&m,0,packed,6,n) && n[0]==3 && (int8_t)n[2]==-13);
 assert(frf_mouse_layout_report_ok(&m,0x1234,0x5678,optical_3825,66));
 memcpy(changed,optical_3825,66);changed[51]=0;
 changed[65]=0xa1;assert(!frf_mouse_layout_report_ok(&m,0,0x3825,changed,66));
 assert(!frf_mouse_layout_report_ok(&m,0,0x3825,optical_3825,65));
 assert(!frf_mouse_decode(0,1,boot,3,n));
 assert(frf_mouse_layout_report_ok(&m,0x1234,0x5678,optical_3825,66));
 const uint8_t yonly[]={1,0,0,0x50,0x00,0};
 const uint8_t right[]={1,2,0,0,0,0};
 assert(frf_mouse_decode(&m,1,yonly,6,n) && n[0]==0 && n[1]==0 && n[2]==5);
 assert(frf_mouse_decode(&m,1,right,6,n) && n[0]==2 && n[1]==0 && n[2]==0);
 /* Generic 16-bit axes with report ID 4, no wheel (not a boot layout). */
 const uint8_t d16[]={0x05,1,0x09,2,0xa1,1,0x85,4,0x09,1,0xa1,0,
 0x05,9,0x19,1,0x29,3,0x15,0,0x25,1,0x75,1,0x95,3,0x81,2,
 0x75,5,0x95,1,0x81,1,0x05,1,0x09,0x30,0x09,0x31,
 0x16,0,0x80,0x26,0xff,0x7f,0x75,16,0x95,2,0x81,6,0xc0,0xc0};
 const uint8_t packet16[]={4,0,0,0,0xf5,0xff};
 assert(frf_mouse_layout_report_ok(&m,1,2,d16,sizeof d16));
 assert(frf_mouse_decode(&m,1,packet16,6,n) && n[0]==0 && n[1]==0 && (int8_t)n[2]==-11 && n[3]==0);
 puts("PASS RC18: independent X/Y/right click, generic IDs, signed 12/16-bit axes, optional wheel, boot/report framing");
}
