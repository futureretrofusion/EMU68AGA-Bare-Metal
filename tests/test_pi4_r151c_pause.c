#include <assert.h>
#include <stdio.h>
#include <pthread.h>
#include "../machine/arm/frf_snap_pause.h"
#include "../machine/arm/frf_snap_vcia.h"
static unsigned gate,stop;
static void *worker(void *unused){
 (void)unused;
 while(!__atomic_load_n(&stop,__ATOMIC_ACQUIRE)){
  if(frf_snap_ack(&gate)){
   while(frf_snap_phase(&gate)==FRF_SNAP_HELD){}
   assert(frf_snap_retire(&gate));
  }
 }
 return 0;
}
int main(void){
 assert(frf_snap_start(&gate));assert(!frf_snap_start(&gate));
 assert(frf_snap_cancel(&gate));assert(!frf_snap_ack(&gate));
 assert(frf_snap_start(&gate));assert(frf_snap_ack(&gate));
 assert(frf_snap_cancel(&gate));assert(frf_snap_retire(&gate));
 pthread_t t;assert(!pthread_create(&t,0,worker,0));
 for(int i=0;i<100000;i++){
  assert(frf_snap_start(&gate));
  if(i&1){while(frf_snap_phase(&gate)==FRF_SNAP_REQUEST){}assert(frf_snap_release(&gate));}
  else assert(frf_snap_cancel(&gate));
  while(frf_snap_phase(&gate)!=FRF_SNAP_IDLE){}
 }
 __atomic_store_n(&stop,1,__ATOMIC_RELEASE);pthread_join(t,0);
 struct frf_vcia_snapshot c={0};c.freq=54000000;c.cia[0].ta=123;c.cia[1].tb=456;c.e_frac=123;
 assert(frf_vcia_snapshot_valid(&c,c.freq));
 c.overlay=1;assert(!frf_vcia_snapshot_valid(&c,c.freq));c.overlay=0;
 c.cia[1].alarm=0x1000000;assert(!frf_vcia_snapshot_valid(&c,c.freq));c.cia[1].alarm=0xffffff;
 c.e_frac=c.freq;assert(!frf_vcia_snapshot_valid(&c,c.freq));c.e_frac=0;
 c.takeover_pending=1;assert(!frf_vcia_snapshot_valid(&c,c.freq));c.takeover_pending=0;
 assert(!frf_vcia_snapshot_valid(&c,26000000));
 puts("PASS R151C: 100000 concurrent request/ack/cancel/release cycles, CIA layout validation");
}
