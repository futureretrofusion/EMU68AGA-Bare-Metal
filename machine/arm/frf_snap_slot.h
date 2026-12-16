/* Same-session FRF save image, no on-disk ABI compatibility yet. */
#ifndef FRF_SNAP_SLOT_H
#define FRF_SNAP_SLOT_H
#include "frf_snap_ranges.h"
#define FRF_SLOT_MAGIC 0x46535331u /* FSS1 */
#define FRF_SLOT_VERSION 0x00031601u
#define FRF_SLOT_BYTES (40u<<20)
#define FRF_SLOT_HDR_BYTES 4096u
struct frf_slot_header {
 uint32_t magic,version,session,bytes,checksum,pc,slave,expmem;
 uint32_t ctx_bytes,cia_bytes,aga_bytes,chip_bytes,fast_bytes,nranges,header_checksum,slave_hash;
 struct frf_snap_range ranges[FRF_SNAP_RANGE_MAX];
};
static inline uint32_t frf_slot_hash(const uint8_t *p,size_t n){
 uint32_t h=2166136261u;for(size_t i=0;i<n;i++)h=(h^p[i])*16777619u;return h;
}
/* AGA-STORM 1.123-1: only the slave's BaseMem belongs to the game.
 * Reject invalid sizes rather than silently restoring all Chip RAM. */
static inline int frf_snap_chip_span_valid(uint32_t base,uint32_t installed){
    return base>=0x400u && !(base&1u) && base<=installed && installed<=(2u<<20);
}
static inline int frf_slot_layout(struct frf_slot_header *h,size_t cap){
 if(!h||cap<FRF_SLOT_HDR_BYTES||!h->ctx_bytes||h->ctx_bytes>4096||
    !h->cia_bytes||h->cia_bytes>4096||!h->aga_bytes||h->aga_bytes>(8u<<20)||
    !frf_snap_chip_span_valid(h->chip_bytes,2u<<20)||!h->nranges||
    !frf_snap_list_valid(h->ranges,h->nranges,FRF_SNAP_RANGE_MAX))return 0;
 uint64_t fast=0;
 for(uint32_t i=0;i<h->nranges;i++)fast+=h->ranges[i].bytes;
 uint64_t total=FRF_SLOT_HDR_BYTES+(uint64_t)h->ctx_bytes+h->cia_bytes+h->aga_bytes+h->chip_bytes+fast;
 if(fast>FRF_SNAP_FAST_MAX||total>cap||total>UINT32_MAX)return 0;
 h->fast_bytes=(uint32_t)fast;h->bytes=(uint32_t)total;return 1;
}
/* Header CRC also covers the saved range list and execution address.
 * Magic is published last, so hash a canonical copy with magic/checksum zero. */
static inline uint32_t frf_slot_header_hash(const struct frf_slot_header *h){
    struct frf_slot_header c=*h;c.magic=0;c.header_checksum=0;
    return frf_slot_hash((const uint8_t*)&c,sizeof c);
}
/* Disk-loaded candidate, before session rebind. The current game's identity
 * and memory layout are checked again at LOAD; no live game RAM is touched.
 * This requires full integrity verification before allowing slot import. */
static inline int frf_slot_importable(const struct frf_slot_header *h,
                                       const uint8_t *slot,size_t capacity)
{
 if(!h||!slot||h->magic!=FRF_SLOT_MAGIC||h->version!=FRF_SLOT_VERSION||
    h->bytes<=FRF_SLOT_HDR_BYTES||h->bytes>capacity||
    h->header_checksum!=frf_slot_header_hash(h))return 0;
 struct frf_slot_header t=*h;
 if(!frf_slot_layout(&t,capacity)||t.bytes!=h->bytes||
    t.fast_bytes!=h->fast_bytes)return 0;
 return h->checksum==frf_slot_hash(slot+FRF_SLOT_HDR_BYTES,
                                  h->bytes-FRF_SLOT_HDR_BYTES);
}
static inline int frf_slot_validate(const struct frf_slot_header *h,size_t cap,
   uint32_t session,uint32_t slave,uint32_t exp,const struct frf_snap_range *game,size_t ng,
   size_t ctx_bytes,size_t cia_bytes,size_t aga_bytes,size_t chip_bytes,
   const uint8_t *payload)
{
    if(!h||!payload||h->magic!=FRF_SLOT_MAGIC||h->version!=FRF_SLOT_VERSION||
       h->session!=session||h->slave!=slave||h->expmem!=exp||
       h->nranges!=ng||ng>FRF_SNAP_RANGE_MAX||!game||
       h->ctx_bytes!=ctx_bytes||h->cia_bytes!=cia_bytes||h->aga_bytes!=aga_bytes||
       h->chip_bytes!=chip_bytes||h->header_checksum!=frf_slot_header_hash(h))return 0;
    struct frf_slot_header c=*h;
    if(!frf_slot_layout(&c,cap)||c.bytes!=h->bytes||c.fast_bytes!=h->fast_bytes)return 0;
    for(size_t i=0;i<ng;i++)
        if(h->ranges[i].addr!=game[i].addr||h->ranges[i].bytes!=game[i].bytes)return 0;
    return h->checksum==frf_slot_hash(payload,h->bytes-FRF_SLOT_HDR_BYTES);
}
#endif
