#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../machine/arm/frf_snap_discover.h"
#define BASE 0x1000000u
static uint8_t ram[0x40000];
static struct frf_snap_free pre,cur;
static int mapped(uint32_t a,uint32_t n,void *u){(void)u;return a>=BASE&&(uint64_t)a+n<=BASE+sizeof ram&&n;}
static int rd(uint32_t a,uint32_t *v,void *u){
 if(!mapped(a,4,u))return 0;
 unsigned p=a-BASE;*v=(uint32_t)ram[p]<<24|(uint32_t)ram[p+1]<<16|(uint32_t)ram[p+2]<<8|ram[p+3];return 1;
}
static void wr(uint32_t a,uint32_t v){unsigned p=a-BASE;for(int i=0;i<4;i++)ram[p+i]=(uint8_t)(v>>(24-8*i));}
static void chunk(uint32_t a,uint32_t next,uint32_t bytes){wr(a,next);wr(a+4,bytes);}
int main(void){
 uint32_t h=BASE+0x100,lo=BASE+0x1000,hi=BASE+0x30000;
 wr(h+16,lo);wr(h+20,lo);wr(h+24,hi);chunk(lo,0,hi-lo);
 assert(frf_snap_walk_headers(&h,1,rd,mapped,0,&pre));
 uint32_t g=BASE+0x1ff8,ge=BASE+0x4000,slave=g+8;
 chunk(lo,ge,g-lo);chunk(ge,0,hi-ge);
 chunk(g,g,ge-g);wr(slave,0x70ff4e75u);wr(slave+4,0x5748444cu);wr(slave+8,0x4f414453u);
 wr(slave+32,0);
 assert(frf_snap_walk_headers(&h,1,rd,mapped,0,&cur));
 struct frf_snap_range game[64];size_t n;uint32_t sl,ex,total;
 assert(frf_snap_discover(&pre,&cur,0,0,rd,mapped,0,game,&n,&sl,&ex,&total));
 assert(n==1&&game[0].addr==g&&sl==slave&&total==ge-g);
 struct frf_snap_range blocked={g,ge-g};
 assert(!frf_snap_discover(&pre,&cur,&blocked,1,rd,mapped,0,game,&n,&sl,&ex,&total));
 wr(slave+32,BASE+0x9000);assert(!frf_snap_discover(&pre,&cur,0,0,rd,mapped,0,game,&n,&sl,&ex,&total));wr(slave+32,0);
 wr(slave+4,0);assert(!frf_snap_discover(&pre,&cur,0,0,rd,mapped,0,game,&n,&sl,&ex,&total));
 chunk(lo,lo,g-lo);assert(!frf_snap_walk_headers(&h,1,rd,mapped,0,&cur));
 assert(!cur.n);
 puts("PASS R151D: real free-list delta, WHDLoad header/signature, reserved range, missing ExpMem, cyclic free list rejection");
}
