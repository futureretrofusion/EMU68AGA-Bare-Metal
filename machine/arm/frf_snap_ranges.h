/* FRF standalone WHDLoad snapshot range guard, based on the 1.123
 * pre-launch free-list baseline approach. Not a guest runtime hook.
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Only explicitly identified WHDLoad blocks may enter a save manifest.
 * A free-list difference alone is NOT evidence of game ownership.
 * All address arithmetic is widened and no guest memory is dereferenced.
 */
#ifndef FRF_SNAP_RANGES_H
#define FRF_SNAP_RANGES_H
#include <stdint.h>
#include <stddef.h>
#define FRF_SNAP_RANGE_MAX 64u
#define FRF_SNAP_FREE_MAX 8192u
#define FRF_SNAP_FAST_MAX (32u<<20)
struct frf_snap_range {uint32_t addr,bytes;};
static inline uint64_t frf_snap_end(struct frf_snap_range r)
{return (uint64_t)r.addr+r.bytes;}
static inline int frf_snap_range_valid(struct frf_snap_range r)
{return r.bytes && frf_snap_end(r)<=0x100000000ULL;}
static inline int frf_snap_range_overlap(struct frf_snap_range a,struct frf_snap_range b)
{return (uint64_t)a.addr<frf_snap_end(b) && (uint64_t)b.addr<frf_snap_end(a);}
static inline int frf_snap_range_contains(struct frf_snap_range a,struct frf_snap_range b)
{return a.addr<=b.addr && frf_snap_end(b)<=frf_snap_end(a);}
static inline int frf_snap_list_valid(const struct frf_snap_range *r,size_t n,size_t limit)
{
    if(n>limit||(!r&&n))return 0;
    for(size_t i=0;i<n;i++){
        if(!frf_snap_range_valid(r[i]))return 0;
        if(i&&frf_snap_end(r[i-1])>r[i].addr)return 0;
    }
    return 1;
}
/* Called only on a trusted, frozen allocation manifest. map_ok must
 * prove each page is writable guest Fast RAM, not MMIO, ROM, host/JIT
 * memory or an aliased mapping. Caller supplies reserved slot ranges
 * and other exclusions, including the chipset buffer. */
typedef int (*frf_snap_map_fn)(uint32_t addr,uint32_t bytes,void *user);
static inline int frf_snap_ranges_validate(
    const struct frf_snap_range *game,size_t ng,
    const struct frf_snap_range *baseline,size_t nb,
    const struct frf_snap_range *current_free,size_t nf,
    const struct frf_snap_range *forbid,size_t nx,
    uint32_t slave,uint32_t expmem,frf_snap_map_fn map_ok,void *user,
    uint32_t *total_out)
{
    if(total_out)*total_out=0;
    if(!ng||!nb||!slave||!map_ok||
       !frf_snap_list_valid(game,ng,FRF_SNAP_RANGE_MAX)||
       !frf_snap_list_valid(baseline,nb,FRF_SNAP_FREE_MAX)||
       !frf_snap_list_valid(current_free,nf,FRF_SNAP_FREE_MAX)||
       !frf_snap_list_valid(forbid,nx,FRF_SNAP_FREE_MAX))return 0;
    uint64_t total=0;int slave_ok=0,exp_ok=!expmem;
    size_t b=0,f=0,x=0;
    for(size_t i=0;i<ng;i++){
        struct frf_snap_range g=game[i];
        /* 1.123 block headers sit eight bytes before a 4KB boundary;
         * the block terminates on a page boundary. Do not accept a
         * huge WHDLoad reservation or a naked OS allocation as a range. */
        if(g.addr<0x200000u || (g.addr&4095u)!=4088u ||
           g.bytes<=8 || g.bytes>=FRF_SNAP_FAST_MAX ||
           (frf_snap_end(g)&4095u))return 0;
        total+=g.bytes;if(total>FRF_SNAP_FAST_MAX)return 0;
        while(b<nb&&frf_snap_end(baseline[b])<=g.addr)b++;
        if(b==nb||!frf_snap_range_contains(baseline[b],g))return 0;
        while(f<nf&&frf_snap_end(current_free[f])<=g.addr)f++;
        if(f<nf&&frf_snap_range_overlap(current_free[f],g))return 0;
        while(x<nx&&frf_snap_end(forbid[x])<=g.addr)x++;
        if(x<nx&&frf_snap_range_overlap(forbid[x],g))return 0;
        if(!map_ok(g.addr,g.bytes,user))return 0;
        if(slave>=(uint64_t)g.addr+8&&
           (uint64_t)slave+0x40<=frf_snap_end(g))slave_ok=1;
        if(expmem>=(uint64_t)g.addr+8&&expmem<frf_snap_end(g))exp_ok=1;
    }
    if(!slave_ok||!exp_ok)return 0;
    if(total_out)*total_out=(uint32_t)total;
    return 1;
}
#endif
