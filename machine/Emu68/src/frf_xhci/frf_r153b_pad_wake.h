/* Per-device wake policy. Idle NAK is not a disconnect.
 * SPDX-License-Identifier: GPL-2.0-only */
#ifndef FRF_R153B_PAD_WAKE_H
#define FRF_R153B_PAD_WAKE_H
#include <stdint.h>
enum { FRF_WAKE_NONE, FRF_WAKE_KICK, FRF_WAKE_RESET_EP, FRF_WAKE_STOP_EP };
static inline unsigned frf_pad_wake_action(unsigned proto,int pending,
   int recovery,unsigned ep_state,uint64_t since,uint64_t now,uint64_t hz,
   uint64_t last_check)
{
    if(proto||!pending||recovery||!hz||!since||now<since||
       now-since<hz*10u||(last_check&&now-last_check<hz*2u))return FRF_WAKE_NONE;
    /* Halted and Error are actual endpoint failures, not radio idle.
       Stopped can be restarted only with a safe dequeue transition. */
    if(ep_state==2u)return FRF_WAKE_RESET_EP;
    if(ep_state==3u||ep_state==4u)return FRF_WAKE_STOP_EP;
    if(ep_state==1u)return FRF_WAKE_KICK;
    return FRF_WAKE_NONE;
}
static inline unsigned frf_pad_reenum_delay(unsigned attempts,int pad_only)
{
    if(attempts<5u)return 1;
    return pad_only?30u:0u;
}
static inline int frf_pad_port_disabled(unsigned st){
    return (st&3u)==1u && !(st&0x10u);
}
static inline int frf_pad_port_suspended(unsigned st){
    return (st&7u)==7u && !(st&0x10u);
}
#endif
