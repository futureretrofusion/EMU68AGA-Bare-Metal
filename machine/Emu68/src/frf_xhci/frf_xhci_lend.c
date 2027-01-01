/* SPDX-License-Identifier: GPL-2.0-only
 * Pi 4 (VL805 xHCI), the ROM's USB driver (Neptune's xhci.device) in charge: what frf_usb/tinyusb/frf_usb_lend.c is on the Pi 3.
 *
 * While AmigaOS runs the controller is not touched. When a game has the machine, nobody answers the controller any more.
 * Then its interrupts are held back at the PCIe bridge - the game would never end one - and keyboards, mice and pads are read
 * here, menu keys included.
 *
 * Nothing of the driver's is given up for that. An xHCI endpoint works through a ring of requests in memory; the driver's rings
 * stay, and at the place where its next request would go stands a link to a ring of ours for a while. Our requests answer to
 * interrupter 1 with an event ring of ours, the driver uses 0 alone. In the end the link goes, and our ring leads back to
 * exactly that place. No command is given, no context changed. */
#include <stdint.h>
#include "support.h"
#include "mmu.h"
#include "frf_native_usb_input.h"
#define LE(x) __builtin_bswap32(x)
#define US(n) (hz*(uint64_t)(n)/1000000u)
extern uintptr_t frf_pcie_rc_va,frf_pcie_win_va; extern uint64_t frf_pcie_win_size;     /* frf_xhci_probe.c */
extern void aga_virtual_mouse_update(int,int,unsigned),aga_virtual_joy_set(int,uint16_t,int),aga_virtual_pad_buttons(int,uint32_t);
extern void frf_os_signs(uint32_t*,int*); extern const volatile uint32_t *frf_os_beat_at(uint32_t);
extern volatile int frf_paused; extern void frf_pause(int);
int frf_lend_on;
volatile uint32_t frf_lend_count[4];             /* taken, 0 (vectors.c would hold keys back: refresh() makes that needless), reports, failed asks */
volatile uint32_t frf_xlend_why,frf_xlend_gates,frf_xlend_backs,frf_xlend_late;
volatile int frf_lend_active,frf_lend_keyboards;
static volatile uint32_t reset_asked;
static uint64_t hz;
static uint64_t ticks(void){ uint64_t t; __asm__ volatile("isb; mrs %0, CNTVCT_EL0":"=r"(t)); return t; }
static uint32_t now_ms(void){ return (uint32_t)(ticks()/(hz/1000u)); }
static void sync(void){ __asm__ volatile("dsb sy":::"memory"); }
/* ---- memory the controller shares: the bridge shows it RAM at its true address */
static volatile uint32_t *at(uint64_t bus){ return (volatile uint32_t*)(0xffffff9000000000ull+bus); }
static void line(const volatile void *p){ __asm__ volatile("dc civac, %0"::"r"(p):"memory"); }
static void lines(const volatile void *p,unsigned n){ for(uintptr_t a=(uintptr_t)p&~63ull;a<(uintptr_t)p+n;a+=64u)line((void*)a); sync(); }
static uint32_t gr(uint64_t a){ line(at(a)); sync(); return LE(*at(a)); }
static uint64_t bus_of(const volatile void *p){ return (uint64_t)mmu_virt2phys((uintptr_t)p); }
static int ram(uint64_t a){ return a>=0x1000u && a<0x80000000ull; }          /* where the driver can have its things */
/* ---- registers */
static uint32_t rd(uintptr_t a){ const uint32_t v=LE(*(volatile uint32_t*)a); sync(); return v; }
static void wr(uintptr_t a,uint32_t v){ sync(); *(volatile uint32_t*)a=LE(v); sync(); }
static uintptr_t op,rt,db; static uint32_t ctxsize;
#define RC(o) (frf_pcie_rc_va+(o))
#define IR(n,o) (rt+0x20u+(n)*0x20u+(o))         /* 0 IMAN, 8 ERSTSZ, 10 ERSTBA, 18 ERDP */
static int link_up(void)
{
    return !(rd(RC(0x9210u))&3u) && (rd(RC(0x4068u))&0x30u)==0x30u;
}
/* the messages of the controller become an interrupt in the bridge (0x4500: status 0, clear 8, mask 0c, set 10, take away 14) */
static int gated; static uint32_t gate_was;
static void gate(int shut)
{
    if(shut==gated)return;
    if(shut){
        if(!frf_pcie_rc_va || !link_up())return;
        gate_was=rd(RC(0x450cu)); wr(RC(0x4510u),0xffffffffu); gated=1; frf_xlend_gates++;
    }else{
        gated=0;
        if(link_up())wr(RC(0x4514u),~gate_was);
    }
}
/* ---- rings */
#define N 32u
struct trb { uint32_t w[4]; };
struct ring { struct trb t[N] __attribute__((aligned(4096))); uint64_t e; uint32_t was[4],mine[4]; uint8_t c,cyc,idx,on; };
#define DEVS 8u
#define SLOTS 12u
static struct ring rings[DEVS+SLOTS] __attribute__((aligned(4096)));     /* endpoint 0 of each device, then the interfaces */
static struct trb ev[256] __attribute__((aligned(4096)));
static uint32_t erst[4] __attribute__((aligned(64)));
static unsigned ev_at,ev_c;
static uint8_t buf[1024] __attribute__((aligned(64)));
static void put(struct trb *t,uint32_t a,uint32_t b,uint32_t s,uint32_t c){ t->w[0]=LE(a); t->w[1]=LE(b); t->w[2]=LE(s); lines(t,16u); t->w[3]=LE(c); lines(t,16u); }
/* Where will the driver put its next request? Up to there the ring's cycle bits are of one kind, from there of the other. */
static int ring_end(uint64_t from,uint64_t *end,unsigned *cycle)
{
    uint64_t p=from&~15ull,head=0;
    for(unsigned i=0;i<4096u;i++){
        if(!ram(p))return 0;
        const uint32_t w=gr(p+12u);
        if(((w>>10)&63u)!=6u){ p+=16u; continue; }
        const uint64_t to=((uint64_t)gr(p+4u)<<32|gr(p))&~15ull;
        if(w&2u){ head=to; break; }
        p=to;
    }
    if(!ram(head))return 0;
    const unsigned first=gr(head+12u)&1u; p=head;
    for(unsigned i=0;i<4096u;i++){
        const uint32_t w=gr(p+12u);
        if((w&1u)!=first){ *end=p; *cycle=first; return 1; }
        if(((w>>10)&63u)!=6u){ p+=16u; continue; }
        if(w&2u)break;
        p=((uint64_t)gr(p+4u)<<32|gr(p))&~15ull;
    }
    *end=head; *cycle=!first; return 1;
}
static int ring_open(struct ring *r,uint64_t from)
{
    unsigned c; uint64_t b=bus_of(r->t); volatile uint32_t *e;
    if(!ring_end(from,&r->e,&c))return 0;
    for(unsigned i=0;i<N;i++)put(&r->t[i],0,0,0,!c);
    r->c=r->cyc=(uint8_t)c; r->idx=0;
    e=at(r->e);
    for(unsigned i=0;i<4u;i++)r->was[i]=e[i];
    r->mine[0]=LE((uint32_t)b); r->mine[1]=LE((uint32_t)(b>>32)); r->mine[2]=0; r->mine[3]=LE((6u<<10)|c);
    e[0]=r->mine[0]; e[1]=r->mine[1]; e[2]=r->mine[2]; lines(e,16u); e[3]=r->mine[3]; lines(e,16u);
    r->on=1; return 1;
}
static uint64_t ring_add(struct ring *r,uint32_t a,uint32_t b,uint32_t s,uint32_t c)
{
    if(r->idx==N-1u){
        const uint64_t h=bus_of(r->t);
        put(&r->t[r->idx],(uint32_t)h,(uint32_t)(h>>32),0,(6u<<10)|2u|r->cyc); r->cyc^=1u; r->idx=0;
    }
    struct trb *t=&r->t[r->idx++];
    put(t,a,b,s,c|r->cyc); return bus_of(t);
}
static void ring_close(struct ring *r)
{
    volatile uint32_t *e=at(r->e);
    if(!r->on)return;
    r->on=0; line(e); sync();
    if(e[0]==r->mine[0] && e[1]==r->mine[1] && e[3]==r->mine[3]){            /* else the driver has written there already */
        e[3]=r->was[3]; lines(e,16u); e[0]=r->was[0]; e[1]=r->was[1]; e[2]=r->was[2]; lines(e,16u);
    }
    put(&r->t[r->idx],(uint32_t)r->e,(uint32_t)(r->e>>32),0,(6u<<10)|(r->cyc!=r->c?2u:0u)|r->cyc);
}
/* ---- devices */
struct keys { uint8_t any,id,ids; uint16_t mods,keys,nkeys,bits,nbits,first; };
static struct dev { uint64_t ctx; uint8_t slot,known,dd[18]; } devs[DEVS];
static struct slot {                             /* one interface */
    uint8_t used,dev,dci,itf,proto,report,kind,k8[8]; uint16_t mps,dlen,rlen; uint8_t rid;
    uint64_t trb; struct keys k;
    uint8_t rep[64] __attribute__((aligned(64))),in[64] __attribute__((aligned(64))); unsigned nrep;
    uint8_t desc[768];
} slots[SLOTS];
enum { K_NONE,K_KEYS,K_MOUSE,K_PAD };
static struct { uint64_t buf; uint8_t slot; uint16_t len; } stale[32]; static unsigned nstale;
static volatile uint32_t asked_cc,asked_left; static uint64_t asked_trb,data_trb; static unsigned asked_slot; static int asked_done;
static void took(struct slot *s,const uint8_t *b,unsigned n),keys_out(void),raw_keys(const uint8_t *b,unsigned n,unsigned ep);
static void queue(unsigned i)
{
    struct slot *s=&slots[i]; const uint64_t b=bus_of(s->in);
    lines(s->in,64u);
    s->trb=ring_add(&rings[DEVS+i],(uint32_t)b,(uint32_t)(b>>32),s->mps|(1u<<22),(1u<<10)|0x24u);
    wr(db+devs[s->dev].slot*4u,s->dci);
}
static void events(void)
{
    for(unsigned n=0;n<16u;n++){
        struct trb *t=&ev[ev_at]; line(t); sync();
        const uint32_t c=LE(((volatile uint32_t*)t->w)[3]);
        if((c&1u)!=ev_c)return;
        const uint64_t p=LE(t->w[0])|(uint64_t)LE(t->w[1])<<32; const uint32_t s=LE(t->w[2]),cc=s>>24,left=s&0xffffffu;
        if(++ev_at==256u){ ev_at=0; ev_c^=1u; }
        { const uint64_t d=bus_of(&ev[ev_at]); wr(IR(1u,0x18u),(uint32_t)d|8u); wr(IR(1u,0x1cu),(uint32_t)(d>>32)); }
        if(((c>>10)&63u)!=32u)continue;
        if(asked_slot && c>>24==asked_slot && ((c>>16)&31u)==1u){
            if(p==data_trb && cc==13u){ asked_left=left; continue; }
            if(p==asked_trb || (cc!=1u && cc!=13u)){ asked_cc=cc; asked_done=1; }
            continue;
        }
        for(unsigned i=0;i<SLOTS;i++){
            struct slot *q=&slots[i];
            if(!q->used || q->trb!=p)continue;
            q->trb=0;
            if(cc==1u || cc==13u){
                uint8_t b[64]; const unsigned g=left<q->mps?q->mps-left:0u;
                lines(q->in,64u);
                for(unsigned k=0;k<g;k++)b[k]=q->in[k];
                if(frf_lend_active){ queue(i); frf_lend_count[2]++; took(q,b,g); }
                else if(q->kind!=K_PAD){         /* the one still out when AmigaOS came back: it gets the key or the move all the same */
                    frf_xlend_late++; took(q,b,g);
                    for(unsigned k=0;k<8u;k++)q->k8[k]=0;
                    if(q->kind==K_KEYS)keys_out(); else aga_virtual_mouse_update(0,0,0u);
                }
            }else frf_xlend_why=0x30000u|cc;     /* gone or halted: the driver sees to it when it is back */
            break;
        }
    }
}
/* The driver's own event ring, looked at only: the requests it had out when AmigaOS stopped still end there. */
static uint64_t dv_seg[16]; static uint32_t dv_n[16]; static unsigned dv_segs,dv_s,dv_i,dv_c;
static int driver_ring(void)
{
    const uint64_t tab=((uint64_t)rd(IR(0u,0x14u))<<32|rd(IR(0u,0x10u)))&~63ull,deq=((uint64_t)rd(IR(0u,0x1cu))<<32|rd(IR(0u,0x18u)))&~15ull;
    dv_segs=rd(IR(0u,8u))&0xffffu;
    if(!dv_segs || dv_segs>16u || !ram(tab))return 0;
    int found=0;
    for(unsigned i=0;i<dv_segs;i++){
        dv_seg[i]=(uint64_t)gr(tab+i*16u+4u)<<32|gr(tab+i*16u); dv_n[i]=gr(tab+i*16u+8u)&0xffffu;
        if(!ram(dv_seg[i]) || !dv_n[i])return 0;
        if(deq>=dv_seg[i] && deq<dv_seg[i]+dv_n[i]*16u){ dv_s=i; dv_i=(unsigned)(deq-dv_seg[i])/16u; found=1; }
    }
    if(!found)return 0;
    if(dv_i)dv_c=gr(deq-4u)&1u;                  /* the one before was taken: of the kind that is now due */
    else{ const unsigned p=(dv_s?dv_s:dv_segs)-1u; dv_c=gr(dv_seg[p]+(dv_n[p]-1u)*16u+12u)&1u; if(!dv_s)dv_c^=1u; }
    return 1;
}
static void driver_events(void)
{
    for(unsigned n=0;n<16u;n++){
        const uint64_t a=dv_seg[dv_s]+dv_i*16u; const uint32_t c=gr(a+12u);
        if((c&1u)!=dv_c)return;
        if(++dv_i==dv_n[dv_s]){ dv_i=0; if(++dv_s==dv_segs){ dv_s=0; dv_c^=1u; } }
        if(((c>>10)&63u)!=32u)continue;
        const uint32_t s=gr(a+8u),cc=s>>24,left=s&0xffffffu; const uint64_t t=(uint64_t)gr(a+4u)<<32|gr(a);
        if((cc!=1u && cc!=13u) || !ram(t) || ((gr(t+12u)>>10)&63u)!=1u)continue;
        if(!frf_lend_active){
            const uint64_t d=(uint64_t)gr(t+4u)<<32|gr(t); const uint32_t len=gr(t+8u)&0x1ffffu,g=left<len?len-left:0u;
            uint8_t b[16];
            if(!(c&(1u<<16)) || !ram(d) || g<8u || g>16u)continue;           /* an IN endpoint, a keyboard's size */
            lines(at(d),g); for(unsigned k=0;k<g;k++)b[k]=((volatile uint8_t*)at(d))[k];
            raw_keys(b,g,(c>>24)<<8|((c>>16)&31u));
            continue;
        }
        for(unsigned i=0;i<SLOTS;i++){
            struct slot *q=&slots[i];
            if(!q->used || devs[q->dev].slot!=c>>24 || q->dci!=((c>>16)&31u))continue;
            const uint64_t d=(uint64_t)gr(t+4u)<<32|gr(t); const uint32_t len=gr(t+8u)&0x1ffffu,g=left<len?len-left:0u;
            uint8_t b[64];
            if(!ram(d) || g>64u || !g)break;
            lines(at(d),g); for(unsigned k=0;k<g;k++)b[k]=((volatile uint8_t*)at(d))[k];
            if(nstale<32u){ stale[nstale].buf=d; stale[nstale].slot=(uint8_t)i; stale[nstale++].len=(uint16_t)g; }
            frf_lend_count[2]++; took(q,b,g);
            break;
        }
    }
}
/* AmigaOS will find these reports when it is back, and take them for new: a key pressed long ago, or a mouse that jumps. Let
 * them say how things are now. */
static void refresh(void)
{
    for(unsigned n=0;n<nstale;n++){
        struct slot *s=&slots[stale[n].slot]; volatile uint8_t *b=(volatile uint8_t*)at(stale[n].buf);
        if(!s->used)continue;
        for(unsigned k=0;k<stale[n].len;k++){
            if(s->kind==K_MOUSE){ if(k || !s->rid || !s->report)b[k]=0; }
            else if(k<s->nrep)b[k]=s->rep[k];
        }
        lines(b,stale[n].len);
    }
    nstale=0;
}
static int back(void);
static int ask(unsigned d,uint8_t type,uint8_t req,uint16_t val,uint16_t idx,void *to,unsigned len)   /* endpoint 0, in: bytes, or -1 */
{
    struct ring *r=&rings[d]; const uint64_t b=bus_of(buf);
    if(len>sizeof buf)len=sizeof buf;
    const uint32_t s0=type|(uint32_t)req<<8|(uint32_t)val<<16; const uint32_t s1=idx|(uint32_t)len<<16;
    lines(buf,len); asked_left=0; asked_done=0;
    (void)ring_add(r,s0,s1,8u|(1u<<22),(2u<<10)|0x40u|(3u<<16));
    data_trb=ring_add(r,(uint32_t)b,(uint32_t)(b>>32),len|(1u<<22),(3u<<10)|(1u<<16)|4u);
    asked_trb=ring_add(r,0,0,1u<<22,(4u<<10)|0x20u);
    asked_slot=devs[d].slot; wr(db+devs[d].slot*4u,1u);
    const uint64_t t=ticks();
    while(!asked_done && ticks()-t<US(250000) && !back())events();
    asked_slot=0;
    if(!asked_done || asked_cc!=1u){ frf_xlend_why=0x10000u|(asked_done?asked_cc:0u)|(uint32_t)req<<8; frf_lend_count[3]++; return -1; }
    lines(buf,len);
    len=asked_left<len?len-asked_left:0u;
    for(unsigned i=0;i<len;i++)((uint8_t*)to)[i]=buf[i];
    return (int)len;
}
/* ---- what the reports look like. Keyboards: as in frf_usb_lend.c */
static void keys_find(struct slot *s)
{
    uint32_t page=0,umin=0,rsize=0,rcount=0,id=0,bit=0,bits[4]={0},ident[4]={0}; int ids=0; unsigned nid=0;
    s->k=(struct keys){0}; s->rlen=0;
    for(unsigned i=0;i<s->dlen;){
        const uint8_t b=s->desc[i++]; unsigned n=b&3u; uint32_t v=0;
        if(b==0xfeu){ if(i<s->dlen)i+=2u+s->desc[i]; continue; }
        if(n==3u)n=4u;
        if(i+n>s->dlen)break;
        for(unsigned k=0;k<n;k++)v|=(uint32_t)s->desc[i+k]<<(8u*k);
        i+=n;
        switch(b&0xfcu){
        case 0x04: page=v; break;
        case 0x74: rsize=v; break;
        case 0x94: rcount=v; break;
        case 0x84: if(id!=v)bit=0; id=v; ids=1; break;
        case 0x18: umin=n==4u?v&0xffffu:v; break;
        case 0x80:
            if(page==7u && !(v&1u) && (!s->k.any || s->k.id==id)){
                const uint16_t a=(uint16_t)(bit+(ids?8u:0u));
                if((v&2u) && rsize==1u && umin==0xe0u && !s->k.mods){ s->k.mods=(uint16_t)(a+1u); s->k.any=1; s->k.id=(uint8_t)id; }
                else if((v&2u) && rsize==1u && rcount>=8u && !s->k.nbits){ s->k.bits=a; s->k.nbits=(uint16_t)rcount; s->k.first=(uint16_t)umin; s->k.any=1; s->k.id=(uint8_t)id; }
                else if(!(v&2u) && rsize==8u && !s->k.nkeys){ s->k.keys=a; s->k.nkeys=(uint16_t)rcount; s->k.any=1; s->k.id=(uint8_t)id; }
            }
            bit+=rsize*rcount; umin=0;
            { unsigned k=0; while(k<nid && ident[k]!=id)k++; if(k==nid && nid<4u)ident[nid++]=id; if(k<4u)bits[k]=bit; }
            break;
        case 0x90: case 0xb0: case 0xa0: case 0xc0: umin=0; break;
        }
    }
    s->k.ids=(uint8_t)ids;
    if(!s->k.nkeys && !s->k.nbits)s->k.any=0;
    s->rid=(uint8_t)(s->k.any?s->k.id:ids?ident[0]:0u);
    for(unsigned k=0;k<nid;k++)if(ident[k]==s->rid)s->rlen=(uint16_t)((bits[k]+7u)/8u+(ids?1u:0u));
}
static int keys_report(const struct slot *s,const uint8_t *b,unsigned len,uint8_t o[8])
{
    unsigned n=2;
    for(unsigned i=0;i<8u;i++)o[i]=0;
    if(s->k.ids && (!len || b[0]!=s->k.id))return 0;
#define BIT(a) ((unsigned)(a)/8u<len && ((b[(a)/8u]>>((a)&7u))&1u))
    if(s->k.mods)for(unsigned i=0;i<8u;i++)if(BIT(s->k.mods-1u+i))o[0]|=(uint8_t)(1u<<i);
    for(unsigned i=0;i<s->k.nkeys;i++){ const unsigned a=s->k.keys/8u+i; if(a<len && b[a] && n<8u)o[n++]=b[a]; }
    for(unsigned i=0;i<s->k.nbits;i++)if(BIT(s->k.bits+i) && s->k.first+i>=4u && s->k.first+i<0xe0u && n<8u)o[n++]=(uint8_t)(s->k.first+i);
#undef BIT
    return 1;
}
static void keys_out(void)                       /* all keyboards as one */
{
    uint8_t o[8]={0}; unsigned n=2;
    for(unsigned i=0;i<SLOTS;i++)if(slots[i].used && slots[i].kind==K_KEYS){
        o[0]|=slots[i].k8[0];
        for(unsigned k=2;k<8u;k++)if(slots[i].k8[k] && n<8u)o[n++]=slots[i].k8[k];
    }
    frf_native_usb_keyboard_report(o);
}
static void took(struct slot *s,const uint8_t *b,unsigned n)
{
    const unsigned i=(unsigned)(s-slots); uint8_t o[8];
    if(!n)return;
    /* which protocol the driver has chosen the device does not have to be asked: the length says it */
    s->report=s->proto && n!=s->rlen && (s->proto==1u?n==8u:n<=4u)?0u:1u;
    if(s->rid && s->report && b[0]!=s->rid && s->kind!=K_PAD)return;
    for(unsigned k=0;k<n;k++)s->rep[k]=b[k];
    s->nrep=n;
    if(s->kind==K_KEYS){
        if(!s->report)for(unsigned k=0;k<8u;k++)o[k]=k==1u?0u:b[k];
        else if(!keys_report(s,b,n,o))return;
        for(unsigned k=0;k<8u;k++)s->k8[k]=o[k];
        keys_out();
    }else if(s->kind==K_MOUSE){
        if(!s->report || i>=8u || !frf_native_usb_mouse_decode_for(i,b,n,o)){
            if(s->report && s->rid)return;
            for(unsigned k=0;k<4u;k++)o[k]=k<n?b[k]:0u;
        }
        frf_native_usb_mouse_report(o,4u);
    }else if(s->kind==K_PAD)(void)frf_native_usb_pad_report_for(i,b,n);
}
/* ---- listening: while AmigaOS runs its driver's event ring and the reports it leads to are looked at, nothing more, to know
 * F12 from F11 (frf_is_f12 in vectors.c). A keyboard not asked yet is known by its reports. */
static void raw_keys(const uint8_t *b,unsigned n,unsigned ep)
{
    extern void frf_raw_key(int);
    static uint8_t had[8]; static unsigned from; uint8_t o[8]; int down=0,f12=0;
    const struct slot *s=0;
    for(unsigned i=0;i<SLOTS;i++)if(slots[i].used && devs[slots[i].dev].slot==ep>>8 && slots[i].dci==(ep&31u))s=&slots[i];
    if(s && s->kind!=K_KEYS)return;
    if(s && s->k.any && n==s->rlen){ if(!keys_report(s,b,n,o))return; }
    else{
        const uint8_t *k=b;
        if(n==9u && b[0])k++;                    /* a report ID in front */
        else if(n!=8u)return;
        if(k[1])return;
        for(unsigned i=2;i<8u;i++){ if((k[i]>=1u && k[i]<=3u) || k[i]>0xa4u)return; for(unsigned j=2;j<i;j++)if(k[i] && k[j]==k[i])return; }
        for(unsigned i=0;i<8u;i++)o[i]=k[i];
    }
    if(from!=ep){ for(unsigned i=0;i<8u;i++)had[i]=0; from=ep; }
    for(unsigned i=2;i<8u;i++){ unsigned k=2; while(k<8u && had[k]!=o[i])k++; if(o[i]>=4u && k==8u){ down=1; f12|=o[i]==0x45u; } }
    for(unsigned i=0;i<8u;i++)had[i]=o[i];
    if(down)frf_raw_key(f12);
}
static uint32_t ctx(unsigned d,unsigned n,unsigned w){ return gr(devs[d].ctx+n*ctxsize+w*4u); }
static int identify(unsigned d)
{
    static uint8_t c[1024]; uint8_t dd[18]; struct slot *s=0; int total; unsigned found=0;
    const uint64_t e0=(uint64_t)ctx(d,1u,3u)<<32|ctx(d,1u,2u);
    if(!ring_open(&rings[d],e0)){ frf_xlend_why=0x40000u|d; return 0; }
    if(ask(d,0x80,6,0x100,0,dd,18)<18)return 0;
    if(devs[d].known){                           /* the same as last time? */
        unsigned k=0; while(k<18u && dd[k]==devs[d].dd[k])k++;
        if(k==18u)return 1;
        devs[d].known=0;
    }
    for(unsigned i=0;i<SLOTS;i++)if(slots[i].dev==d)slots[i].used=0;
    if(ask(d,0x80,6,0x200,0,c,9)<9)return 0;
    total=c[2]|c[3]<<8; if(total>(int)sizeof c)total=sizeof c;
    if((total=ask(d,0x80,6,0x200,0,c,(unsigned)total))<9)return 0;
    for(unsigned i=0;i+1u<(unsigned)total && c[i]>=2u && i+c[i]<=(unsigned)total;i+=c[i]){
        const uint8_t *b=c+i;
        if(b[1]==4u && b[0]>=9u){
            s=0;
            if(b[5]!=3u || b[3])continue;
            for(unsigned k=0;k<SLOTS && !s;k++)if(!slots[k].used)s=&slots[k];
            if(!s)break;
            s->used=1; s->dev=(uint8_t)d; s->itf=b[2]; s->proto=b[6]==1u?b[7]:0u; s->dci=0; s->dlen=0; s->kind=K_NONE; s->nrep=0; s->trb=0;
            for(unsigned k=0;k<8u;k++)s->k8[k]=0;
        }else if(b[1]==0x21u && s && b[0]>=9u){
            s->dlen=(uint16_t)(b[7]|b[8]<<8); if(s->dlen>sizeof s->desc)s->dlen=sizeof s->desc;
        }else if(b[1]==5u && s && b[0]>=7u && (b[3]&3u)==3u && (b[2]&0x80u) && !s->dci){
            const unsigned dci=(b[2]&15u)*2u+1u,st=ctx(d,dci,0u)&7u;
            if(dci<=(ctx(d,0u,0u)>>27) && (st==1u || st==3u) && ((ctx(d,dci,1u)>>3)&7u)==7u)s->dci=(uint8_t)dci;    /* the driver has it open */
            s->mps=(uint16_t)((b[4]|b[5]<<8)&0x7ffu); if(s->mps>64u)s->mps=64u;
        }
    }
    for(unsigned i=0;i<SLOTS;i++){
        s=&slots[i];
        if(!s->used || s->dev!=d)continue;
        if(!s->dci || !s->mps){ s->used=0; continue; }
        const int g=s->dlen?ask(d,0x81,6,0x2200,s->itf,s->desc,s->dlen):0;
        s->dlen=(uint16_t)(g>0?g:0);
        keys_find(s);
        if(s->proto==1u || (s->k.any && s->proto!=2u))s->kind=K_KEYS;
        else if(s->proto==2u){ s->kind=K_MOUSE; if(i<8u && s->dlen)(void)frf_native_usb_mouse_set_descriptor_for(i,s->desc,s->dlen); }
        else if(i<8u && s->dlen){
            const uint32_t v=dd[8]|(uint32_t)dd[9]<<8,p=dd[10]|(uint32_t)dd[11]<<8;
            frf_native_usb_pad_set_identity_for(i,v,p);
            if(v==0x057eu && p==0x2009u?frf_native_usb_pad_enable_switchpro_for(i):
               v==0x2563u && p==0x0576u?frf_native_usb_pad_enable_shanwan_for(i):frf_native_usb_pad_set_descriptor_for(i,s->desc,s->dlen))s->kind=K_PAD;
        }
        if(s->kind==K_NONE){ s->used=0; continue; }
        found++;
    }
    if(back())return 0;
    for(unsigned k=0;k<18u;k++)devs[d].dd[k]=dd[k];
    devs[d].known=1;
    kprintf("[USB] while AmigaOS stands still: %02x%02x:%02x%02x slot %d, %d interfaces\n",dd[9],dd[8],dd[11],dd[10],devs[d].slot,found);
    return 1;
}
/* ---- when */
static uint32_t os_exec,here_ms,look_ms,alive_ms,again_ms,paused_ms,beat_was;
static const volatile uint32_t *beat_at;
static int elsewhere;                            /* another ExecBase, or none, at address 4 */
static int beat(void){ if(!beat_at || *beat_at==beat_was)return 0; beat_was=*beat_at; return 1; }
static int back(void)
{
    uint32_t x; int irqs;
    if(reset_asked)return 1;
    frf_os_signs(&x,&irqs);
    if(elsewhere)return x==os_exec;
    return beat();
}
static void silence(void)
{
    static const uint8_t none[8];
    frf_native_usb_keyboard_report(none);
    aga_virtual_mouse_update(0,0,0u);
    for(int p=0;p<2;p++){ aga_virtual_joy_set(p,0u,0); aga_virtual_pad_buttons(p,0u); }
    for(unsigned i=0;i<SLOTS;i++)for(unsigned k=0;k<8u;k++)slots[i].k8[k]=0;
}
static void close_all(void)
{
    for(unsigned i=0;i<SLOTS;i++)if(rings[DEVS+i].on){ ring_close(&rings[DEVS+i]); wr(db+devs[slots[i].dev].slot*4u,slots[i].dci); }
    for(unsigned d=0;d<DEVS;d++)if(rings[d].on){ ring_close(&rings[d]); wr(db+devs[d].slot*4u,1u); }
}
static uint32_t late_ms;
static int late(void){ for(unsigned i=0;i<SLOTS;i++)if(slots[i].used && slots[i].trb)return 1; return 0; }
static void give(void)
{
    if(frf_lend_active){
        refresh(); close_all(); frf_lend_active=0; frf_lend_keyboards=0; silence(); frf_xlend_backs++; late_ms=now_ms();
        kprintf("[USB] AmigaOS is back: its driver goes on\n");
    }
    gate(0);
}
static uint64_t dcbaa;
static int find(void)                            /* the controller, where the driver has put it, and running */
{
    uint32_t v;
    if(!link_up()){ frf_xlend_why=1; return 0; }
    if(!gated && !elsewhere && rd(RC(0x450cu))==0xffffffffu){ frf_xlend_why=6; return 0; }     /* the driver is not that far */
    const uint32_t idx=rd(RC(0x9000u)); wr(RC(0x9000u),1u<<20);
    const uint32_t id=rd(RC(0x8000u)),cmd=rd(RC(0x8004u)),bar=rd(RC(0x8010u)); wr(RC(0x9000u),idx);
    const uint64_t off=(uint64_t)(bar&~15u)-rd(RC(0x400cu));
    if(id==0xffffffffu || !(cmd&2u) || off>=frf_pcie_win_size){ frf_xlend_why=2; return 0; }
    const uintptr_t m=frf_pcie_win_va+off;
    v=rd(m); op=m+(v&0xffu); db=m+(rd(m+0x14u)&~3u); rt=m+(rd(m+0x18u)&~31u); ctxsize=rd(m+0x10u)&4u?64u:32u;
    if(v==0xffffffffu || ((rd(m+4u)>>8)&0x7ffu)<2u){ frf_xlend_why=3; return 0; }
    dcbaa=((uint64_t)rd(op+0x34u)<<32|rd(op+0x30u))&~63ull;
    if(!(rd(op)&1u) || (rd(op+4u)&0x1005u) || !ram(dcbaa) || !driver_ring()){ frf_xlend_why=4; return 0; }
    return 1;
}
static uint32_t heard_ms,heard_at; static int listening;
static void listen(uint32_t ms)
{
    static uint64_t next; const uint64_t t=ticks();
    if(alive_ms<2000u || gated || (int64_t)(t-next)<0)return;
    next=t+US(4);                                /* the driver takes a report out of its buffer within microseconds */
    if(!listening){
        if(ms-heard_ms<500u)return;
        heard_ms=ms; listening=find(); return;
    }
    const uint32_t was=dv_s<<16|dv_i;
    driver_events();
    if(was!=(dv_s<<16|dv_i))heard_ms=ms;
    else if(ms-heard_ms>=1000u){                 /* quiet: is this still the place, the ring still that one? */
        heard_ms=ms;
        if(!link_up() || !(rd(op)&1u)){ listening=0; return; }
        const uint64_t deq=((uint64_t)rd(IR(0u,0x1cu))<<32|rd(IR(0u,0x18u)))&~15ull;
        if(deq!=dv_seg[dv_s]+dv_i*16u && heard_at++>=2u){ listening=0; heard_at=0; }
        else if(deq==dv_seg[dv_s]+dv_i*16u)heard_at=0;
    }
}
static int take(void)
{
    unsigned n=0;
    listening=0;
    if(!find())return 0;
    const uint64_t dc=dcbaa;
    gate(1);
    { const uint64_t e=bus_of(erst),d=bus_of(ev);
      if((rd(IR(1u,8u))&0xffffu)!=1u || rd(IR(1u,0x10u))!=(uint32_t)e){
        for(unsigned i=0;i<256u;i++)for(unsigned k=0;k<4u;k++)ev[i].w[k]=0;
        lines(ev,sizeof ev); ev_at=0; ev_c=1;
        erst[0]=LE((uint32_t)d); erst[1]=LE((uint32_t)(d>>32)); erst[2]=LE(256u); erst[3]=0; lines(erst,16u);
        wr(IR(1u,0u),1u); wr(IR(1u,8u),1u); wr(IR(1u,0x18u),(uint32_t)d); wr(IR(1u,0x1cu),(uint32_t)(d>>32));
        wr(IR(1u,0x10u),(uint32_t)e); wr(IR(1u,0x14u),(uint32_t)(e>>32));
      } }
    nstale=0;
    /* the controller's own list of devices */
    for(unsigned s=1;s<=32u && n<DEVS;s++){
        const uint64_t c=((uint64_t)gr(dc+s*8u+4u)<<32|gr(dc+s*8u))&~63ull;
        if(!ram(c) || (gr(c+12u)>>27)!=3u || (gr(c)&(1u<<26)))continue;      /* configured, and no hub */
        unsigned any=0;
        for(unsigned i=2;i<=(gr(c)>>27);i++)any|=((gr(c+i*ctxsize+4u)>>3)&7u)==7u && (gr(c+i*ctxsize)&7u);
        if(!any)continue;
        if(devs[n].ctx!=c || devs[n].slot!=s){
            devs[n].ctx=c; devs[n].slot=(uint8_t)s; devs[n].known=0;
            for(unsigned i=0;i<SLOTS;i++)if(slots[i].dev==n)slots[i].used=0;
        }
        n++;
    }
    for(unsigned d=n;d<DEVS;d++){ devs[d].ctx=0; devs[d].known=0; for(unsigned i=0;i<SLOTS;i++)if(slots[i].dev==d)slots[i].used=0; }
    if(!n){ frf_xlend_why=5; return 0; }
    for(unsigned d=0;d<n && !back();d++)if(!identify(d))for(unsigned i=0;i<SLOTS;i++)if(slots[i].dev==d)slots[i].used=0;
    frf_lend_keyboards=0;
    if(!back())for(unsigned i=0;i<SLOTS;i++){
        struct slot *s=&slots[i]; unsigned d=s->dev;
        if(!s->used)continue;
        s->trb=0; s->nrep=0;
        if(!ring_open(&rings[DEVS+i],(uint64_t)ctx(d,s->dci,3u)<<32|ctx(d,s->dci,2u))){ s->used=0; devs[d].known=0; frf_xlend_why=0x50000u|i; continue; }
        if(s->kind==K_KEYS)frf_lend_keyboards++;
    }
    frf_lend_active=1; frf_lend_count[0]++;
    for(unsigned i=0;i<SLOTS;i++)if(slots[i].used && rings[DEVS+i].on)queue(i);
    return 1;
}
void frf_xlend_reset(void){ __atomic_store_n(&reset_asked,1u,__ATOMIC_RELEASE); }       /* the Amiga starts again: so does its driver */
void frf_xlend_begin(void)
{
    __asm__ volatile("mrs %0, CNTFRQ_EL0":"=r"(hz));
    reset_asked=0; here_ms=look_ms=now_ms(); frf_lend_on=1;
}
void frf_xlend_step(void)                        /* CPU1, again and again */
{
    extern int frf_boot_holding(void);
    uint32_t x; int irqs; const uint32_t ms=now_ms();
    if(!frf_lend_on || !frf_pcie_rc_va)return;
    if(__atomic_exchange_n(&reset_asked,0u,__ATOMIC_ACQ_REL)){
        /* the driver resets the controller, and unmasks what it needs, when it starts */
        if(frf_lend_active){ frf_lend_active=0; frf_lend_keyboards=0; silence(); }
        for(unsigned i=0;i<DEVS+SLOTS;i++)rings[i].on=0;
        for(unsigned i=0;i<DEVS;i++)devs[i].known=0;
        for(unsigned i=0;i<SLOTS;i++)slots[i].used=0;
        gated=0; listening=0; os_exec=0; beat_at=0; alive_ms=0; elsewhere=0; here_ms=ms; return;
    }
    if(!frf_paused || frf_lend_keyboards)paused_ms=ms;
    else if(ms-paused_ms>5000u)frf_pause(0);     /* a pause the keys could never end is none */
    frf_os_signs(&x,&irqs);
    if(os_exec && !elsewhere && x!=os_exec){ elsewhere=1; if(alive_ms>1000u)gate(1); }
    if(!elsewhere && !frf_lend_active)listen(ms);
    if(elsewhere?x==os_exec:beat()){             /* AmigaOS lives */
        if(elsewhere){ elsewhere=0; beat_was=*beat_at; }
        give();
        if(alive_ms<30000u && ms-here_ms<600u)alive_ms+=ms-here_ms;
        here_ms=ms;
        if(late() && ms-late_ms<600000u && link_up())events();
        return;
    }
    if(!elsewhere && ms-look_ms>=50u && !frf_lend_active){
        look_ms=ms;
        const volatile uint32_t *const p=irqs?frf_os_beat_at(x):0;
        if(p && p!=beat_at){ beat_at=p; beat_was=*p; os_exec=x; here_ms=ms; alive_ms=0; }
    }
    if(frf_boot_holding()){ here_ms=ms; return; }
    if(frf_lend_active){ driver_events(); events(); return; }
    /* never while AmigaOS only pauses for breath */
    if(!os_exec || ms-here_ms<(alive_ms<5000u?(elsewhere?3000u:8000u):elsewhere?400u:alive_ms<30000u?4000u:1500u) || ms-again_ms<500u)return;
    again_ms=ms;
    if(!take() && !elsewhere)gate(0);
    if(back())give();
}
/* for the menu (core 3) */
static char *say(char *p,const char *t,uint32_t v,unsigned base)
{
    char d[12]; unsigned n=0;
    while(*t)*p++=*t++;
    do d[n++]="0123456789abcdef"[v%base]; while((v/=base) && n<12u);
    while(n)*p++=d[--n];
    *p=0; return p;
}
const char *frf_lend_text(void)
{
    static char o[2][112]; static unsigned k; unsigned n=0,m=0; char *p;
    if(!frf_lend_on)return 0;
    for(unsigned i=0;i<DEVS;i++)n+=devs[i].known;
    for(unsigned i=0;i<SLOTS;i++)m+=slots[i].used;
    k^=1u; p=o[k];
    p=say(p,"USB: ",m,10); p=say(p,"/",n,10); p=say(p," T",frf_lend_count[0],10); p=say(p," B",frf_xlend_backs,10); p=say(p," R",frf_lend_count[2],10);
    p=say(p," F",frf_lend_count[3],10); (void)say(p," ",frf_xlend_why,16);
    return o[k];
}
