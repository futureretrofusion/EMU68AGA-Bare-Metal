#include <assert.h>
#include <stdio.h>
#include "../machine/arm/frf_snap_ranges.h"
static int mapped(uint32_t a,uint32_t n,void *user)
{(void)user;return a>=0x10000000u&&(uint64_t)a+n<=0x12000000u;}
int main(void){
 struct frf_snap_range base[]={{0x10000000,0x1000000}};
 struct frf_snap_range game[]={{0x10000ff8,0x2008},{0x10010ff8,0x4008}};
 struct frf_snap_range free_now[]={{0x10004000,0x1000},{0x10020000,0x1000}};
 struct frf_snap_range reserved[]={{0x10e00000,0x200000}};
 uint32_t total=0;
 #define CHECK(s,e) frf_snap_ranges_validate(game,2,base,1,free_now,2,reserved,1,s,e,mapped,0,&total)
 assert(CHECK(0x10001000,0x10011000)&&total==0x6010);
 assert(!CHECK(0x10004000,0x10011000)&&total==0); /* slave not in game */
 assert(!CHECK(0x10001000,0x10020000)); /* expmem outside */
 assert(!CHECK(0x10002ff0,0x10011000)); /* truncated slave header */
 free_now[0].addr=0x10002000;assert(!CHECK(0x10001000,0x10011000));
 free_now[0].addr=0x10004000;
 reserved[0].addr=0x10010000;assert(!CHECK(0x10001000,0x10011000));
 reserved[0].addr=0x10e00000;
 game[1].addr=0x10001ff8;assert(!CHECK(0x10001000,0x10011000)); /* overlap */
 game[1].addr=0x10010ff8;
 base[0].bytes=0x10000;assert(!CHECK(0x10001000,0x10011000)); /* outside baseline */
 base[0].bytes=0x1000000;
 game[1].bytes=0xffffffff;assert(!CHECK(0x10001000,0x10011000)); /* overflow */
 game[1].bytes=0x4008;
 assert(!frf_snap_ranges_validate(game,2,base,1,free_now,2,reserved,1,0x10001000,0,0,0,&total));
 assert(CHECK(0x10001000,0)); /* optional expansion */
 puts("PASS R151B: WHDLoad range manifest, free baseline, exclusions, mapped RAM, slave/ExpMem, overflow and overlap rejection");
}
