/* SPDX-License-Identifier: GPL-2.0-only
 * Pi3B+ LAN7515 / LAN7800 frame codec; based on existing USPi framing.
 * USB control/PHY/MAC and SANA-II are separate implementation steps.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define LAN78_HDR_RX 10u
#define LAN78_HDR_TX 8u
#define LAN78_MAX_FRAME 1518u
static uint32_t getle(const uint8_t *p) {
return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static void putle(uint8_t *p,uint32_t v){
p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24);
}
int frf_lan78_pack_tx(uint8_t *out,size_t cap,const uint8_t *f,size_t n){
if(!out||!f||n<14||n>LAN78_MAX_FRAME||cap<LAN78_HDR_TX||n>cap-LAN78_HDR_TX)return -1;
putle(out,(uint32_t)n|0x00400000u);putle(out+4,0);
memcpy(out+LAN78_HDR_TX,f,n);
return (int)(n+LAN78_HDR_TX);
}
int frf_lan78_parse_rx(const uint8_t *buf,size_t n,
                       const uint8_t **frame,size_t *frame_len){
if(!buf||!frame||!frame_len||n<LAN78_HDR_RX)return -1;
uint32_t st=getle(buf);
size_t wire=(size_t)(st&0x3fffu);
if(st&0x00400000u||wire<18u||wire>LAN78_MAX_FRAME+4u||wire>n-LAN78_HDR_RX)return -1;
*frame=buf+LAN78_HDR_RX;*frame_len=wire-4u;
return 0;
}
