#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../machine/arm/frf_snap_status.h"
int main(void){
 assert(!strcmp(frf_snap_readiness(0,1,0),"RUN START"));
 assert(!strcmp(frf_snap_readiness(0,1,6),"REGISTERING"));
 assert(!strcmp(frf_snap_readiness(0,1,-8),"RAM MAP FAIL"));
 assert(!strcmp(frf_snap_readiness(0,1,-9),"MEM LIST FAIL"));
 assert(!strcmp(frf_snap_readiness(1,2,1),"UNAVAILABLE"));
 assert(!frf_snap_readiness(1,1,1));
 for(int st=-12;st<=6;st++)for(unsigned slots=0;slots<=4;slots++){
    unsigned w=frf_snap_status_word(st,slots);
    assert((w&0xff00)==0xa500&&((w>>4)&7)==slots);
    assert(((w&0x80)?-(int)(w&15):(int)(w&15))==st);
 }
 puts("PASS R152C: readiness states and status encoding");
}
