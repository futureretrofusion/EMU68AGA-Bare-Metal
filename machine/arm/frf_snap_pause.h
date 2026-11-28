/* FRF bounded two-core snapshot rendezvous. SPDX-License-Identifier: GPL-2.0-only */
#ifndef FRF_SNAP_PAUSE_H
#define FRF_SNAP_PAUSE_H
enum { FRF_SNAP_IDLE, FRF_SNAP_REQUEST, FRF_SNAP_HELD, FRF_SNAP_RELEASE };
static inline unsigned frf_snap_phase(const unsigned *p){
    return __atomic_load_n(p,__ATOMIC_ACQUIRE);
}
static inline int frf_snap_transition(unsigned *p,unsigned from,unsigned to){
    return __atomic_compare_exchange_n(p,&from,to,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}
/* Only CPU0 starts/cancels/releases; only core3 acknowledges and retires.
   Timeout and acknowledgement can race, so never unconditionally clear. */
static inline int frf_snap_start(unsigned *p){return frf_snap_transition(p,FRF_SNAP_IDLE,FRF_SNAP_REQUEST);}
static inline int frf_snap_ack(unsigned *p){return frf_snap_transition(p,FRF_SNAP_REQUEST,FRF_SNAP_HELD);}
static inline int frf_snap_cancel(unsigned *p){
    if(frf_snap_transition(p,FRF_SNAP_REQUEST,FRF_SNAP_IDLE))return 1;
    return frf_snap_transition(p,FRF_SNAP_HELD,FRF_SNAP_RELEASE);
}
static inline int frf_snap_release(unsigned *p){return frf_snap_transition(p,FRF_SNAP_HELD,FRF_SNAP_RELEASE);}
static inline int frf_snap_retire(unsigned *p){return frf_snap_transition(p,FRF_SNAP_RELEASE,FRF_SNAP_IDLE);}
#endif
