#include <assert.h>
#include <stdio.h>
#include "../machine/arm/frf_rtg_handoff.h"
int main(void){
 frf_desktop_return d={0};frf_native_claim c={0};
 uint64_t os=0x4000ull|(0x8000ull<<32), ags=0x4000ull|(0x9000ull<<32);
 assert(!frf_desktop_return_step(&d,1,0,0,0x10000,os,0));
 for(int i=0;i<10000;i++) assert(!frf_native_claim_step(&c,&d,1,0,1,200,0,0x10000,ags,0));
 for(int i=0;i<1000;i++) assert(!frf_native_claim_step(&c,&d,1,0,1,200,1,0x10000,os,0));
 for(int i=0;i<2;i++)assert(!frf_native_claim_step(&c,&d,1,0,1,200,1,0x10000,ags,0));
 assert(frf_native_claim_step(&c,&d,1,0,1,200,1,0x10000,ags,0));
 assert(!frf_native_claim_step(&c,&d,0,1,0,0,0,0x10000,ags,0));
 for(int i=0;i<4;i++)assert(!frf_native_claim_step(&c,&d,1,0,1,200,1,0x10000,os,1));
 assert(frf_native_claim_step(&c,&d,1,0,1,200,1,0x10000,os,1));
 uint32_t img[64*64]={0};
 for(int y=8;y<56;y++)for(int x=8;x<56;x++)img[y*64+x]=0x999999;
 assert(!frf_visible_picture(img,64,64,8,56,8,55)); /* grey interior black border */
 for(int y=16;y<48;y++)for(int x=32;x<48;x++)img[y*64+x]=0x224488;
 assert(frf_visible_picture(img,64,64,8,56,8,55));
 assert(!frf_visible_picture(img,64,64,10000,-10000,0,63));
 puts("PASS R150B: COP2-only screen switch, shared context native picture, grey placeholder hold, bounds");
}
