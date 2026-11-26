/* FRF save-state packing, derived from AGA-STORM 1.123 tools/agaboot/state.c.
 * SPDX-License-Identifier: GPL-2.0-only
 * Byte run/literal encoding only; no I/O and no guest-memory writes.
 */
#ifndef FRF_SNAP_PACK_H
#define FRF_SNAP_PACK_H
#include <stddef.h>
#include <stdint.h>
#define FRF_SNAP_FILE_MAGIC "FRFS0001"
static inline size_t frf_snap_pack(const uint8_t *src,size_t n,uint8_t *out,size_t cap)
{
    if(!src||!out||!n)return 0;
    size_t i=0,o=0;
    while(i<n){
        size_t r=1;
        while(r<128 && r<n-i && src[i+r]==src[i])++r;
        if(r>=3){
            if(cap-o<2)return 0;
            out[o++]=(uint8_t)(257-r);out[o++]=src[i];i+=r;
        }else{
            size_t l=0;
            while(l<128&&l<n-i){
                if(n-i-l>=3&&src[i+l]==src[i+l+1]&&src[i+l]==src[i+l+2])break;
                ++l;
            }
            if(!l||cap-o<1+l)return 0;
            out[o++]=(uint8_t)(l-1);
            for(size_t k=0;k<l;k++)out[o++]=src[i+k];
            i+=l;
        }
    }
    return o;
}
/* On failure the caller must discard the entire scratch destination.
 * Exact output length and complete consumption required; 0x80 rejected. */
static inline int frf_snap_unpack(const uint8_t *src,size_t n,uint8_t *out,size_t want)
{
    if(!src||!out||!n||!want)return 0;
    size_t i=0,o=0;
    while(i<n&&o<want){
        unsigned c=src[i++];
        if(c==128)return 0;
        size_t len=c<128?c+1:257-c;
        if(len>want-o)return 0;
        if(c<128){
            if(len>n-i)return 0;
            for(size_t k=0;k<len;k++)out[o++]=src[i++];
        }else{
            if(i==n)return 0;
            uint8_t v=src[i++];
            for(size_t k=0;k<len;k++)out[o++]=v;
        }
    }
    return i==n&&o==want;
}
#endif
