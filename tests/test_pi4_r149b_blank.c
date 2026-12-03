#include <assert.h>
#include <stdio.h>
#include "../machine/arm/frf_rtg_handoff.h"
int main(void) {
 frf_rtg_handoff h; frf_rtg_handoff_init(&h,10);
 assert(!frf_native_present(0,0,0,0));
 assert(frf_native_present(1,0,0,0));
 for(int i=0;i<3000;i++) {
  int native=(i%97)==0;
  int rtg=frf_rtg_handoff_step(&h,20,20,30,native,0,1);
  assert(frf_native_present(native,1,rtg,0));
 }
 assert(!frf_native_present(0,1,0,1));
 assert(frf_rtg_handoff_step(&h,40,20,30,0,1,1));
 assert(!frf_native_present(0,1,1,0));
 assert(!frf_rtg_handoff_step(&h,40,20,30,1,1,0));
 assert(frf_native_present(1,0,0,0));
 puts("PASS: 3000 native frames including prolonged blanking, explicit yield, external RTG takeover and native return");
}
