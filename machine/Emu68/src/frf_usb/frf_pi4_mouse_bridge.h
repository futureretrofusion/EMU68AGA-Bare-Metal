/* SPDX-License-Identifier: GPL-2.0-only
 * R146 Pi4 mouse decoding adapted to per-interface TinyUSB state. */
#ifndef FRF_PI4_MOUSE_BRIDGE_H
#define FRF_PI4_MOUSE_BRIDGE_H
#include <stdint.h>
struct R144MouseField {
    unsigned bit,size,valid;
    int32_t logical_min;
};
struct R144MouseLayout {
    unsigned valid,id,has_id;
    struct R144MouseField button[3],x,y,wheel;
};

static uint32_t r144_bits(const uint8_t *p,unsigned len,unsigned bit,unsigned n)
{
    if(!p || !n || n>16u || (uint64_t)bit+n>(uint64_t)len*8u)return 0u;
    uint32_t v=0u;
    for(unsigned i=0u;i<n;i++)
        if(p[(bit+i)>>3u]&(1u<<((bit+i)&7u)))v|=1u<<i;
    return v;
}
static int32_t r144_sign(uint32_t x,unsigned bits)
{
    if(!bits || bits>32u)return 0;
    if(bits==32u)return (int32_t)x;
    const uint32_t sign=1u<<(bits-1u),mask=(1u<<bits)-1u;
    x&=mask;
    return (int32_t)((x^sign)-sign);
}
static int32_t r144_value(const struct R144MouseField *f,
                          const uint8_t *p,unsigned len)
{
    uint32_t v=r144_bits(p,len,f->bit,f->size);
    return f->logical_min<0?r144_sign(v,f->size):(int32_t)v;
}
static inline int frf_native_usb_mouse_set_descriptor_for(struct R144MouseLayout *layout,const uint8_t *desc,unsigned len)
{
    *layout=(struct R144MouseLayout){0};
    if(!desc || len<12u || len>512u)return 0;
    struct R144MouseLayout m={0};
    uint16_t offsets[256]={0};
    uint32_t page=0u,rsize=0u,rcount=0u,rid=0u;
    int32_t logical_min=0,logical_max=0;
    unsigned usages[32]={0},nusage=0u,umin=0u,umax=0u;
    unsigned depth=0u,active_depth=0u;
    /* HID Global Push/Pop is permitted; fail closed on stack overflow. */
    struct {uint32_t page,size,count,id;int32_t min,max;} globals[4];
    unsigned top=0u;
    for(unsigned at=0;at<len;){
        unsigned prefix=desc[at++];
        if(prefix==0xfeu){
            if(at+2u>len)return 0;
            unsigned skip=desc[at];at+=2u;
            if(skip>len-at)return 0;
            at+=skip;continue;
        }
        unsigned size=prefix&3u;if(size==3u)size=4u;
        if(size>len-at)return 0;
        uint32_t val=0u;
        for(unsigned k=0;k<size;k++)val|=(uint32_t)desc[at+k]<<(8u*k);
        at+=size;
        unsigned type=(prefix>>2u)&3u,tag=prefix>>4u;
        if(type==1u){
            switch(tag){
            case 0:page=val;break;
            case 1:logical_min=r144_sign(val,size*8u);break;
            case 2:logical_max=logical_min<0?r144_sign(val,size*8u):(int32_t)val;break;
            case 7:rsize=val;break;
            case 8:rid=val&255u;break;
            case 9:rcount=val;break;
            case 10:
                if(top>=4u)return 0;
                globals[top].page=page;globals[top].size=rsize;
                globals[top].count=rcount;globals[top].id=rid;
                globals[top].min=logical_min;globals[top].max=logical_max;
                ++top;break;
            case 11:
                if(!top)return 0;
                --top;page=globals[top].page;rsize=globals[top].size;
                rcount=globals[top].count;rid=globals[top].id;
                logical_min=globals[top].min;logical_max=globals[top].max;
                break;
            default:break;
            }
        } else if(type==2u){
            if(tag==0u){if(nusage<32u)usages[nusage++]=val;}
            if(tag==1u)umin=val;
            if(tag==2u)umax=val;
        } else if(type==0u){
            if(tag==10u){
                unsigned usage=nusage?usages[0]:umin;
                ++depth;
                if(!active_depth && page==1u && usage==2u && val==1u)
                    active_depth=depth; /* Mouse application */
            }else if(tag==12u){
                if(active_depth==depth)active_depth=0u;
                if(depth)--depth;
            }else if(tag==8u){
                if(!rsize || rsize>32u || rcount>128u ||
                   (uint64_t)rsize*rcount>512u)return 0;
                unsigned base=offsets[rid];
                if(rid && base==0u)base=8u;
                if((uint64_t)base+(uint64_t)rsize*rcount>512u)return 0;
                offsets[rid]=(uint16_t)(base+rsize*rcount);
                if(active_depth && !(val&1u) && (val&2u)){
                    for(unsigned k=0;k<rcount;k++){
                        unsigned usage=k<nusage?usages[k]:
                                 (umin && umin+k<=umax?umin+k:0u);
                        struct R144MouseField *f=0;
                        if(page==9u && usage>=1u && usage<=3u)
                            f=&m.button[usage-1u];
                        if(page==1u && usage==0x30u)f=&m.x;
                        if(page==1u && usage==0x31u)f=&m.y;
                        if(page==1u && usage==0x38u)f=&m.wheel;
                        if(f && !f->valid && rsize<=16u &&
                           (page!=1u || (val&4u)) &&
                           (!m.valid || m.id==rid)){
                            f->bit=base+k*rsize;
                            f->size=rsize;
                            f->logical_min=logical_min;
                            f->valid=1u;
                            m.id=rid;
                            m.has_id=rid!=0u;
                            m.valid=1u;
                        }
                    }
                }
            }
            nusage=umin=umax=0u; /* Local HID usages expire at main item */
        }
    }
    if(!m.valid || !m.x.valid || !m.y.valid || !m.wheel.valid ||
       !m.button[0].valid || m.x.logical_min>=0 ||
       m.y.logical_min>=0 || m.wheel.logical_min>=0)
        return 0;
    *layout=m;
    return 1;
}
static inline int frf_native_usb_mouse_decode_for(const struct R144MouseLayout *m,const uint8_t *bytes,unsigned len,
                                    uint8_t normalized[4])
{
    if(!m || !m->valid || !bytes || !len || !normalized)return 0;
    if(m->has_id && bytes[0]!=m->id)return 0;
    const struct R144MouseField *fields[6]={
        &m->button[0],&m->button[1],&m->button[2],&m->x,&m->y,&m->wheel
    };
    for(unsigned k=0;k<6u;k++){
        const struct R144MouseField *f=fields[k];
        if(f->valid && ((uint64_t)f->bit+f->size>(uint64_t)len*8u))
            return 0;
    }
    unsigned buttons=0u;
    for(unsigned k=0;k<3u;k++)
        if(m->button[k].valid && r144_value(&m->button[k],bytes,len))
            buttons|=1u<<k;
    int32_t x=r144_value(&m->x,bytes,len);
    int32_t y=r144_value(&m->y,bytes,len);
    int32_t wheel=r144_value(&m->wheel,bytes,len);
    if(x>127)x=127;
    if(x< -127)x=-127;
    if(y>127)y=127;
    if(y< -127)y=-127;
    if(wheel>127)wheel=127;
    if(wheel< -127)wheel=-127;
    normalized[0]=(uint8_t)buttons;
    normalized[1]=(uint8_t)(int8_t)x;
    normalized[2]=(uint8_t)(int8_t)y;
    normalized[3]=(uint8_t)(int8_t)wheel;
    return 1;
}
/* R146-M3825: observed actual Studio Main device 0000:3825 (Nov 24).
 * HID Report ID 1, three button bits, X/Y as packed signed 12-bit
 * relative values, and 8-bit signed wheel: six bytes on the wire.
 *
 * The R145 boot-protocol fallback intentionally keeps every OTHER
 * mouse untouched. Never switch on VID/PID alone: verify the full live
 * descriptor and the decoder's exact expected bit mapping first.
 * A different clone reusing vendor 0000/product 3825 stays on boot. */
static inline int frf_native_usb_mouse_3825_report_ready_for(struct R144MouseLayout *layout,
       uint32_t vid,uint32_t pid,const uint8_t *desc,unsigned len)
{
    static const uint8_t exact_desc[66]={
        0x05u, 0x01u, 0x09u, 0x02u, 0xa1u, 0x01u, 0x85u, 0x01u, 0x09u, 0x01u, 0xa1u, 0x00u,
        0x05u, 0x09u, 0x19u, 0x01u, 0x29u, 0x03u, 0x15u, 0x00u, 0x25u, 0x01u, 0x95u, 0x03u,
        0x75u, 0x01u, 0x81u, 0x02u, 0x95u, 0x01u, 0x75u, 0x05u, 0x81u, 0x01u, 0x05u, 0x01u,
        0x09u, 0x30u, 0x09u, 0x31u, 0x16u, 0x00u, 0xf8u, 0x26u, 0xffu, 0x07u, 0x75u, 0x0cu,
        0x95u, 0x02u, 0x81u, 0x06u, 0x09u, 0x38u, 0x15u, 0x81u, 0x25u, 0x7fu, 0x75u, 0x08u,
        0x95u, 0x01u, 0x81u, 0x06u, 0xc0u, 0xc0u
    };
    if(vid!=0u || pid!=0x3825u || !desc ||
       len!=sizeof exact_desc)return 0;
    for(unsigned i=0;i<sizeof exact_desc;i++)
        if(desc[i]!=exact_desc[i])return 0;
    if(!frf_native_usb_mouse_set_descriptor_for(layout,desc,len))return 0;
    /* Synthetic Report ID 1, L+R, X+25, Y-13, wheel +1;
       X/Y packed as 0xff3019 (little-endian 24-bit). */
    static const uint8_t probe[6]={1u,3u,0x19u,0x30u,0xffu,1u};
    uint8_t n[4]={0u};
    return frf_native_usb_mouse_decode_for(layout,probe,sizeof probe,n) &&
           n[0]==3u && (int8_t)n[1]==25 && (int8_t)n[2]==-13 &&
           (int8_t)n[3]==1;
}

/* Only an unambiguous standard four-byte descriptor can supply passive wheel
 * data; never interpret a wireless report ID as a wheel or as a button. */
static inline int frf_mouse_passive_layout(const struct R144MouseLayout *m)
{
    if(!m->valid || m->has_id || m->x.bit!=8 || m->y.bit!=16 ||
       m->wheel.bit!=24 || m->x.size!=8 || m->y.size!=8 || m->wheel.size!=8)return 0;
    for(unsigned i=0;i<3;i++)
        if(m->button[i].valid && (m->button[i].bit!=i || m->button[i].size!=1))return 0;
    return 1;
}
/* The cached USB device descriptor is the wire-format descriptor.
 * TinyUSB's public VID/PID accessor rejects idVendor==0, hiding genuine
 * 0000:3825 devices. Use the cached descriptor at HID mount instead.
 * Explicit byte decoding is independent of the big-endian ARM build. */
static inline int frf_mouse_device_identity(const uint8_t *d,unsigned n,
                                             uint16_t *vid,uint16_t *pid)
{
    if(!d || n!=18u || d[0]!=18u || d[1]!=1u || !d[17])return 0;
    *vid=(uint16_t)((unsigned)d[8]|((unsigned)d[9]<<8));
    *pid=(uint16_t)((unsigned)d[10]|((unsigned)d[11]<<8));
    return 1;
}
/* Pi4 uses the actual descriptor to normalize wheel-capable reports.
 * Permit other relative mice, never use VID/PID as the sole gate. */
static inline int frf_mouse_report_ready(struct R144MouseLayout *m,
                                         const uint8_t *desc,unsigned len)
{
    return frf_native_usb_mouse_set_descriptor_for(m,desc,len);
}
static inline int frf_mouse_boot_wheel(const struct R144MouseLayout *m,
                                      const uint8_t *data,unsigned len)
{
    /* Do not confuse ID+buttons+X+Y with buttons+X+Y+wheel. */
    if(!data || len<4u || (data[0]&0xf8u))return 0;
    if(m && m->valid && m->has_id && data[0]==m->id)return 0;
    return (int)(int8_t)data[3];
}
static inline uint8_t frf_wheel_key(int delta){return delta>0?0x7b:0x7a;}

#endif
