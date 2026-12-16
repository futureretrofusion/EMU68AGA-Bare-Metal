#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "frf_vc4_storm125_focus_notice.h"
int main(void){
 frf_vc4_focus_notice s={0};
 assert(!frf_vc4_focus_accept(&s,0x5a0f));
 assert(!frf_vc4_focus_accept(&s,0x8002));
 assert(!frf_vc4_focus_accept(&s,0xffff));
 assert(s.updates==0);
 assert(frf_vc4_focus_accept(&s,0x8001));
 assert(s.rtg_front && s.updates==1);
 assert(frf_vc4_focus_accept(&s,0x8000));
 assert(!s.rtg_front && s.updates==2);
 assert(!frf_vc4_focus_accept(0,0x8001));
 puts("PASS upstream VideoCore 1.125 VC4 focus protocol: 8000/8001 accepted as passive hints, other commands untouched");
 return 0;
}
