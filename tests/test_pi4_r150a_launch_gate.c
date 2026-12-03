#include <assert.h>
#include <stdio.h>
#include "../machine/arm/frf_rtg_handoff.h"
enum { BOOT=10, NATIVE_A=20, NATIVE_B=30, RTG=40 };
typedef struct { frf_rtg_handoff h; frf_desktop_return d; frf_native_claim c; } State;
static int present(State *s, uint32_t live,int own,int raw,int lines,int data,uint32_t vbr,uint32_t cop,int leave)
{
 int external=live==RTG;
 int claim=frf_native_claim_step(&s->c,&s->d,external||s->h.rtg_owns,own,raw,lines,data,vbr,cop,0);
 int rtg=frf_rtg_handoff_step(&s->h,live,NATIVE_A,NATIVE_B,claim,external,own);
 int ctx=raw;
 if(external&&!s->d.known&&!data)ctx=0;
 if(s->d.release_latch&&!own)ctx=claim;
 if(frf_desktop_return_step(&s->d,external,own,ctx,vbr,cop,leave)){
    s->h.rtg_owns=1;s->h.saw_native_off=!raw;s->h.prev_native=!!claim;s->c.useful_run=0;return 0;
 }
 return frf_native_present(claim,own,rtg,0);
}
int main(void){
 State s={0};frf_rtg_handoff_init(&s.h,BOOT);
 assert(present(&s,BOOT,0,1,200,1,0,0x4000,0)); /* native boot unchanged */
 assert(!present(&s,RTG,0,1,200,0,0x10000,0x4000,0)); /* immediate external desktop */
 assert(s.d.known);
 /* Requester: grey blank DMA indefinitely, including changed Copper. */
 for(int i=0;i<10000;i++)
    assert(!present(&s,RTG,0,1,200,0,0x10000,0x5000,0));
 for(int i=0;i<100;i++)
    assert(!present(&s,RTG,0,1,200,1,0x10000,0x4000,0)); /* desktop context */
 for(int i=0;i<30;i++){
    assert(!present(&s,RTG,0,1,200,1,0x10000,0x9000,0));
    assert(!present(&s,RTG,0,1,200,0,0x10000,0x9000,0));
 }
 for(int game=0;game<4;game++){
    uint32_t vbr=game&1?0x20000:0x10000;
    for(int i=0;i<2;i++) assert(!present(&s,RTG,0,1,200,1,vbr,0x9000,0));
    assert(present(&s,RTG,0,1,200,1,vbr,0x9000,0)); /* verified native claim */
    assert(present(&s,NATIVE_A,1,1,200,1,vbr,0x9000,0));
    for(int i=0;i<3000;i++) assert(present(&s,NATIVE_A,1,0,0,0,vbr,0,0)); /* game blanking */
    assert(present(&s,NATIVE_A,1,0,0,0,0x10000,0x4000,0)); /* exit evidence 1 */
    assert(!present(&s,NATIVE_A,1,0,0,0,0x10000,0x4000,0)); /* exit evidence 2 */
    assert(!present(&s,RTG,0,1,200,0,0x10000,0x4000,0));
 }
 puts("PASS R150A: 10000 requester frames, transient data, immediate P96 takeover, 4 launches/exits incl NoVBRMove, 12000 game blanks");
}
