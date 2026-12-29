/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FRF_R154B_PAIRING_H
#define FRF_R154B_PAIRING_H
#include <stdint.h>
/* Do not reset a receiver while its USB identity is changing.
 * Detach immediately, then require a quiet connected interval.
 * Never let repeated connection changes erase the reset cooldown. */
struct frf_pairing_guard { uint64_t quiet_until,reset_after; };
static inline void frf_pairing_edge(struct frf_pairing_guard *g,uint64_t now,uint64_t hz,int attached){
 g->quiet_until=attached?now+hz*3u:0;
}
static inline int frf_pairing_can_reset(const struct frf_pairing_guard *g,uint64_t now){
 return now>=g->quiet_until&&now>=g->reset_after;
}
static inline void frf_pairing_reset(struct frf_pairing_guard *g,uint64_t now,uint64_t hz){
 g->reset_after=now+hz*10u;
}
/* Physical removal bypasses reset cooldown, but never triggers a reset. */
static inline int frf_pairing_service(const struct frf_pairing_guard *g,uint64_t now,int attached){
 return !attached||frf_pairing_can_reset(g,now);
}
#endif
