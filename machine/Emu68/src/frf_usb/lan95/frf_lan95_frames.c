/* SPDX-License-Identifier: GPL-2.0-only
 * LAN95xx framing only; no USB ownership or Ethernet activation.
 */
#include "frf_lan95_frames.h"
#define MAX_RX 1536u
#define MAX_TX 1518u
static uint32_t rd(const uint8_t *p) {
return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static void wr(uint8_t *p,uint32_t v) {
p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24);
}
int frf_lan95_pack_tx(uint8_t *o,size_t cap,const uint8_t *f,size_t n) {
if(!o||!f||n<14||n>MAX_TX||cap<8||n>cap-8)return -1;
wr(o,(uint32_t)n|(1u<<13)|(1u<<12));wr(o+4,(uint32_t)n);
for(size_t i=0;i<n;i++)o[8+i]=f[i];
return (int)(n+8);
}
int frf_lan95_parse_rx(const uint8_t *d,size_t n,frf_lan95_rx_cb cb,void *u){
if(!d||!cb)return -1;
size_t pos=0;int accepted=0;
while(pos<n){
if(n-pos<4)return -1;
uint32_t st=rd(d+pos);size_t wire=(st>>16)&0x3fffu;
if(wire<4||wire>MAX_RX||wire>n-pos-4)return -1;
if(!(st&((1u<<30)|(1u<<15)))){cb(d+pos+4,wire-4,u);accepted++;}
size_t pad=(wire+3u)&~(size_t)3u;
if(pad>n-pos-4){if(wire==n-pos-4)return accepted;return -1;}
pos+=4+pad;
}
return accepted;
}
