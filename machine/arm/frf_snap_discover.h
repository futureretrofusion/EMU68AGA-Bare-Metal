/* WHDLoad allocation discovery, adapted from AGA-STORM 1.123.
 * SPDX-License-Identifier: GPL-2.0-only
 * Callback is a checked guest BIG ENDIAN 32-bit reader. No raw guest pointers.
 */
#ifndef FRF_SNAP_DISCOVER_H
#define FRF_SNAP_DISCOVER_H
#include "frf_snap_ranges.h"
#define FRF_SNAP_HDR_MAX 8u
typedef int (*frf_snap_read_fn)(uint32_t addr,uint32_t *value,void *user);
struct frf_snap_free {
    struct frf_snap_range r[FRF_SNAP_FREE_MAX];
    size_t n;
};
static inline int frf_snap_insert(struct frf_snap_free *f,struct frf_snap_range r){
    if(!frf_snap_range_valid(r)||f->n>=FRF_SNAP_FREE_MAX)return 0;
    size_t i=f->n;
    while(i&&f->r[i-1].addr>r.addr)i--;
    if(i&&frf_snap_end(f->r[i-1])>r.addr)return 0;
    if(i<f->n&&frf_snap_end(r)>f->r[i].addr)return 0;
    for(size_t k=f->n;k>i;k--)f->r[k]=f->r[k-1];
    f->r[i]=r;f->n++;return 1;
}
static inline int frf_snap_walk_headers(const uint32_t *hdr,size_t nh,
        frf_snap_read_fn rd,frf_snap_map_fn map,void *u,struct frf_snap_free *out)
{
    out->n=0;
    if(!nh||nh>FRF_SNAP_HDR_MAX||!rd||!map)return 0;
    for(size_t i=0;i<nh;i++){
        uint32_t h=hdr[i],c,l,hi;
        if(h<0x01000000u||h>0xffffffe0u||!map(h,32,u)||
           !rd(h+16,&c,u)||!rd(h+20,&l,u)||!rd(h+24,&hi,u)||
           l<0x01000000u||hi<=l||!map(l,hi-l,u))goto fail;
        uint32_t prev=l;
        while(c){
            uint32_t next,b;
            if((c&7u)||c<prev||c>hi-8||
               !rd(c,&next,u)||!rd(c+4,&b,u)||b<8||(b&7u)||b>hi-c||
               !frf_snap_insert(out,(struct frf_snap_range){c,b}))goto fail;
            prev=c+b;c=next;
        }
    }
    return 1;
fail:out->n=0;return 0;
}
/* Scan only baseline-free / currently allocated gaps. Large WHDLoad
 * reservations are not considered. Limit work and require unique slave. */
static inline int frf_snap_scan_gap(uint32_t pos,uint32_t len,
    frf_snap_read_fn rd,void *u,struct frf_snap_range *game,size_t *ng)
{
    if(len<8||len>=FRF_SNAP_FAST_MAX)return 1;
    uint64_t end=(uint64_t)pos+len;
    uint64_t p=(((uint64_t)pos+8+4095)&~4095ull)-8;
    while(p+8<=end){
        uint32_t a,b;
        if(!rd((uint32_t)p,&a,u)||!rd((uint32_t)p+4,&b,u))return 0;
        if(a==p&&b>8&&b<FRF_SNAP_FAST_MAX&&p+b<=end&&!((p+b)&4095)){
            if(*ng>=FRF_SNAP_RANGE_MAX)return 0;
            game[(*ng)++]=(struct frf_snap_range){(uint32_t)p,b};
            p+=b+4088;
        }else p+=4096;
    }
    return 1;
}
static inline int frf_snap_discover(const struct frf_snap_free *base,
    const struct frf_snap_free *cur,const struct frf_snap_range *forbid,size_t nx,
    frf_snap_read_fn rd,frf_snap_map_fn map,void *u,
    struct frf_snap_range *game,size_t *ng,uint32_t *slave,uint32_t *exp,uint32_t *total)
{
    *ng=0;*slave=0;*exp=0;*total=0;
    if(!base->n||!frf_snap_list_valid(base->r,base->n,FRF_SNAP_FREE_MAX)||
        !frf_snap_list_valid(cur->r,cur->n,FRF_SNAP_FREE_MAX))return 0;
    size_t f=0;
    for(size_t i=0;i<base->n;i++){
        uint64_t p=base->r[i].addr,end=frf_snap_end(base->r[i]);
        while(f<cur->n&&frf_snap_end(cur->r[f])<=p)f++;
        for(size_t j=f;j<cur->n&&cur->r[j].addr<end&&p<end;j++){
            uint64_t q=cur->r[j].addr;
            if(q>p&&!frf_snap_scan_gap((uint32_t)p,(uint32_t)(q-p),rd,u,game,ng))return 0;
            if(frf_snap_end(cur->r[j])>p)p=frf_snap_end(cur->r[j]);
        }
        if(p<end&&!frf_snap_scan_gap((uint32_t)p,(uint32_t)(end-p),rd,u,game,ng))return 0;
    }
    /* Limit total before scanning for signature. */
    uint64_t sum=0;
    for(size_t i=0;i<*ng;i++){
        sum+=game[i].bytes;if(sum>FRF_SNAP_FAST_MAX||!map(game[i].addr,game[i].bytes,u))return 0;
        for(uint64_t p=(game[i].addr+11ull)&~3ull;p+0x40<=frf_snap_end(game[i]);p+=4){
            uint32_t a,b,c;
            if(!rd((uint32_t)p,&a,u))return 0;
            if(a!=0x70ff4e75u)continue;
            if(!rd((uint32_t)p+4,&b,u)||!rd((uint32_t)p+8,&c,u))return 0;
            if(b!=0x5748444cu||c!=0x4f414453u)continue;
            if(*slave||!rd((uint32_t)p+32,exp,u))return 0;
            *slave=(uint32_t)p;
        }
    }
    return frf_snap_ranges_validate(game,*ng,base->r,base->n,cur->r,cur->n,
           forbid,nx,*slave,*exp,map,u,total);
}
#endif
