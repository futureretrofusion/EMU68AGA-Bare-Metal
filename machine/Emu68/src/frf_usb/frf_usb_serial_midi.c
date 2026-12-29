/* SPDX-License-Identifier: GPL-2.0-only
 * MIDI bytes <-> USB-MIDI event packets, from the Pi 5 build (u_core.c). Runs on CPU1. */
#include "frf_usb_serial_midi.h"
struct frf_midi_link frf_midi_link;
static void (*send_packet)(const uint8_t packet[4]);
unsigned frf_midi_room(void)
{
    struct frf_midi_link *m=&frf_midi_link;
    if(!m->listening)return 256u;
    return (uint8_t)(__atomic_load_n(&m->to_amiga_t,__ATOMIC_ACQUIRE)-m->to_amiga_h-1u);
}
void frf_midi_from_usb(const uint8_t p[4])
{
    static const uint8_t len[16]={0,0,2,3,3,1,2,3,3,3,3,3,2,2,3,1};
    struct frf_midi_link *m=&frf_midi_link; const unsigned l=len[p[0]&15u]; const uint8_t h=m->to_amiga_h;
    if(!m->listening || frf_midi_room()<l)return;
    for(unsigned k=0;k<l;k++)m->to_amiga[(uint8_t)(h+k)]=p[1u+k];
    __atomic_store_n(&m->to_amiga_h,(uint8_t)(h+l),__ATOMIC_RELEASE);
}
static void midi_byte(uint8_t b)
{
    static uint8_t st,need,n,d[3],sx; uint8_t p[4];
#define SEND(cin,x,y,z) do{ p[0]=(uint8_t)(cin); p[1]=(x); p[2]=(y); p[3]=(z); send_packet(p); }while(0)
    if(b>=0xf8u){ SEND(0x0f,b,0,0); return; }
    if(b==0xf0u){ sx=1; st=0; n=1; d[0]=b; d[1]=d[2]=0; return; }
    if(b==0xf7u){ if(sx){ d[n++]=b; for(unsigned k=n;k<3u;k++)d[k]=0; SEND(4u+n,d[0],d[1],d[2]); } sx=0; n=0; return; }
    if(b>=0x80u){
        sx=0; n=0; st=b; need=b<0xc0u||(b>=0xe0u&&b<0xf0u)||b==0xf2u?2u:(b<0xe0u||b==0xf1u||b==0xf3u)?1u:0u;
        if(!need){ if(b==0xf6u)SEND(0x05,b,0,0); st=0; }
        return;
    }
    if(sx){ d[n++]=b; if(n==3u){ SEND(0x04,d[0],d[1],d[2]); n=0; } return; }
    if(!st)return;
    d[n++]=b; if(n<need)return;
    SEND(st<0xf0u?st>>4:need==1u?0x02u:0x03u,st,d[0],need==2u?d[1]:0u); n=0; if(st>=0xf0u)st=0;
#undef SEND
}
void frf_midi_service(void (*send)(const uint8_t packet[4]),int (*ready)(void))
{
    struct frf_midi_link *m=&frf_midi_link; send_packet=send;
    for(unsigned k=0;k<64u && m->to_usb_t!=__atomic_load_n(&m->to_usb_h,__ATOMIC_ACQUIRE) && ready();k++){
        const uint8_t t=m->to_usb_t; midi_byte(m->to_usb[t]); __atomic_store_n(&m->to_usb_t,(uint8_t)(t+1u),__ATOMIC_RELEASE);
    }
}
