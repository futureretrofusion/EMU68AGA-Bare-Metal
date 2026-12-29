/* gcc -Wall -Wextra -I machine/arm tests/test_pi3_snap_find.c && ./a.out */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "frf_snap_find.h"
#define LO 0x40000000u
#define SZ (128u<<20)
static uint8_t *fast,chip[2<<20];
static uint8_t *at(uint32_t a){return a<sizeof chip?chip+a:a>=LO&&a<LO+SZ?fast+(a-LO):0;}
static int rd(uint32_t a,uint32_t *v){
    uint8_t *p=at(a);if(!p||(a&1)||!at(a+3))return 0;
    *v=(uint32_t)p[0]<<24|p[1]<<16|p[2]<<8|p[3];return 1;}
static void wr(uint32_t a,uint32_t v){uint8_t *p=at(a);p[0]=v>>24;p[1]=v>>16;p[2]=v>>8;p[3]=v;}
static int map(uint32_t a,uint32_t n){return a>=LO&&(uint64_t)a+n<=(uint64_t)LO+SZ;}
#define CHECK(x) do{if(!(x)){printf("FAIL line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static void exec_at(uint32_t eb,uint32_t h1,uint32_t l1,uint32_t u1,uint32_t h2,uint32_t l2,uint32_t u2){
    wr(4,eb);wr(eb+38,~eb);wr(eb+20,40u<<16);
    uint32_t L=eb+322;
    wr(L,h1);wr(L+4,0);wr(L+8,h2);
    wr(h1,h2);wr(h1+4,L);wr(h1+8,10u<<24);wr(h1+12,5);wr(h1+20,l1);wr(h1+24,u1);
    wr(h2,L+4);wr(h2+4,h1);wr(h2+8,10u<<24);wr(h2+12,3);wr(h2+20,l2);wr(h2+24,u2);
}
static uint32_t block(uint32_t page,uint32_t bytes){wr(page-8,page-8);wr(page-4,bytes+8);return page;}
static void slave_at(uint32_t a,uint32_t base,uint32_t exp){
    wr(a,0x70FF4E75);wr(a+4,0x5748444C);wr(a+8,0x4F414453);wr(a+12,0x00110005);wr(a+16,base);wr(a+32,exp);}
int main(void){
    fast=calloc(1,SZ);
    struct fs_region r[FS_HDRS];unsigned n=0;
    static struct fs_block bl[FS_BLOCKS];struct fs_scan s={bl,0};struct fs_game g;
    n=fs_learn(rd,map,r,n);CHECK(n==0);
    exec_at(0x676,LO,LO+32,LO+SZ,0x420,0x440,0x200000);
    n=fs_learn(rd,map,r,n);CHECK(n==1&&r[0].hdr==LO&&r[0].hi==LO+SZ);
    CHECK(fs_learn(rd,map,r,n)==1);
    /* free list: a small hole, then everything from +100 MB down to +64 MB free */
    uint32_t A=LO+0x1000000;            /* the game's area: allocated 16 MB..64 MB, all in one gap */
    wr(LO+16,LO+0x100000);wr(LO+0x100000,LO+0x4000000);wr(LO+0x100004,0x10000);
    wr(LO+0x4000000,0);wr(LO+0x4000004,0x2000000);
    CHECK(fs_find(rd,r,n,&s,0x200000,0x1000,&g)==FS_NO_GAME);
    /* an old game's slave in free memory must not be seen */
    block(LO+0x4100000,0x8000);slave_at(LO+0x4100100,0x80000,0);
    CHECK(fs_find(rd,r,n,&s,0x200000,0x1000,&g)==FS_NO_GAME);
    uint32_t sl=block(A,0x9000),ex=block(A+0x10000,0x80000),ki=block(A+0x100000,0x80000),wh=block(A+0x200000,0x4000);
    slave_at(sl+0x20,0x100000,ex);wr(ki,0x11144EF9);
    /* and one inside a 40 MB reservation: skipped with it */
    uint32_t big=block(LO+0x1400000,0x2800000);slave_at(big+0x5000+0x20,0x80000,0);block(big+0x5000,0x3000);
    CHECK(fs_find(rd,r,n,&s,0x200000,0x1000,&g)==FS_OK);
    CHECK(g.slave==sl+0x20&&g.exp==ex&&g.base==0x100000&&g.n==3&&s.n==4);
    CHECK(g.own[0].addr==sl-8&&g.own[1].addr==ex-8&&g.own[2].addr==ki-8&&g.bytes==0x9000+0x80000*2+24);
    CHECK(fs_owns(&g,sl)&&!fs_owns(&g,wh+4)&&!fs_owns(&g,sl-8)&&fs_owns(&g,ex+0x7ffff)&&!fs_owns(&g,ex+0x80000));
    uint32_t id=g.ident;
    /* the emulated Kickstart's Exec: nothing new is learnt from it */
    exec_at(0x676,ex,ex+32,ex+0x80000,0x420,0x440,0x100000);wr(ex+16,0);
    CHECK(fs_learn(rd,map,r,n)==1&&r[0].hdr==LO);
    /* a second slave: the PC decides, else nobody */
    uint32_t s2=block(A+0x300000,0x2000);slave_at(s2,0x80000,0);
    CHECK(fs_find(rd,r,n,&s,0x200000,0x1000,&g)==FS_AMBIGUOUS);
    CHECK(fs_find(rd,r,n,&s,0x200000,s2+0x100,&g)==FS_OK&&g.slave==s2&&g.ident!=id);
    CHECK(fs_find(rd,r,n,&s,0x200000,sl+0x100,&g)==FS_OK&&g.slave==sl+0x20&&g.ident==id);
    wr(s2,0);
    /* ExpMem that is nobody's block: not a running game */
    wr(sl+0x20+32,LO+0x500000);CHECK(fs_find(rd,r,n,&s,0x200000,0x1000,&g)==FS_NO_GAME);wr(sl+0x20+32,ex);
    /* a free list in motion */
    wr(LO+0x100004,0x7fffffff);CHECK(fs_find(rd,r,n,&s,0x200000,0x1000,&g)==FS_NO_LIST);
    puts("snap find: all checks passed");return 0;
}
