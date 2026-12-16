/* SPDX-License-Identifier: GPL-2.0-only
 * AGA-STORM 1.125 Xbox 360 wireless receiver protocol for native
 * Pi3 TinyUSB: FF/5D/81 (receiver) vs FF/5D/01 (wired controller).
 * Interface may have a paired headset (FF/5D/82) to leave unclaimed.
 * No PS3/PS4, Xbox One GIP, generic HID or phone guesswork.
 */
#ifndef FRF_XPAD_360_WIRELESS_H
#define FRF_XPAD_360_WIRELESS_H
#include <stdint.h>
typedef struct {
    int16_t x,y;
    uint8_t dpad,face;
} frf_xpad_360_buttons;
static inline int frf_xpad_360_unpack(int wireless,const uint8_t *raw,
    uint16_t length,frf_xpad_360_buttons *out)
{
    if(!raw||!out) return 0;
    if(wireless) {
        /* Receiver header 00 01 00 F0, followed by 00 13 frame.
         * Connection notifications 08 80/08 00 never carry button
         * state and must not be passed to the Amiga guest. */
        if(length<18u || raw[0]!=0x00u || !(raw[1]&1u) ||
           raw[4]!=0x00u || raw[5]!=0x13u) return 0;
        raw+=4u;length-=4u;
    } else if(length<14u || raw[0]!=0x00u || raw[1]!=0x14u)
        return 0;
    out->dpad=raw[2]&0x0fu;
    out->face=raw[3]&0xf0u; /* A=10 B=20 X=40 Y=80 */
    out->x=(int16_t)((uint16_t)raw[6]|((uint16_t)raw[7]<<8));
    out->y=(int16_t)((uint16_t)raw[8]|((uint16_t)raw[9]<<8));
    return 1;
}
static inline int frf_xpad_360_receiver_presence(const uint8_t *b,
    uint16_t n,int *connected)
{
    if(!b||!connected||n<2u||b[0]!=0x08u) return 0;
    if(b[1]!=0x80u && b[1]!=0x00u) return 0;
    *connected=(b[1]&0x80u)!=0u;
    return 1;
}
#endif
