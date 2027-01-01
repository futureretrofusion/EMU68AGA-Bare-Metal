/* SPDX-License-Identifier: GPL-2.0-only
 * Pi 3 (DWC2), the ROM's USB driver in charge.
 *
 * While AmigaOS runs we only look: the channels the driver uses (0-5) name the devices it talks to - address, and behind a
 * hub the hub and its port. When nothing moves on them any more, AmigaOS stands still. Then channel 7 is ours, with its
 * interrupt left masked: the devices are asked what they are, and keyboards, mice and pads are read as our own driver
 * reads them, menu keys included. The driver's first move ends it: keys up, sticks centred, channel 7 as it was.
 * Nothing that belongs to the driver is written: not its channels, not the shared registers. */
#undef _FORTIFY_SOURCE
#include <string.h>
#include "tusb.h"
#include "support.h"
#include "frf_usb_lend.h"
#include "../../frf_bt/frf_bt.h"

extern uint32_t tusb_time_millis_api(void);
extern void *tusb_app_virt_to_phys(void*);
extern uintptr_t mmu_virt2phys(uintptr_t);
extern void frf_native_usb_keyboard_boot_report(const uint8_t[8]),frf_native_usb_keyboard_force_release(void);
extern int frf_xpad_interface_kind(uint16_t,uint16_t,uint8_t,uint8_t,uint8_t,uint8_t);
extern void frf_xpad_lend_open(uint8_t,uint8_t,int,uint8_t,uint16_t,uint16_t);
extern void frf_xpad_lend_report(uint8_t,uint8_t,const uint8_t*,uint16_t),frf_xpad_lend_close(uint8_t);

#define CH 7u
#define R(o)    __builtin_bswap32(*(volatile uint32_t*)(uintptr_t)(0xf2980000u+(o)))
#define HC(c,o) (0x500u+(c)*0x20u+(o))          /* 0 CHAR, 4 SPLT, 8 INT, C INTMSK, 10 TSIZ, 14 DMA */
static inline void W(uint32_t o,uint32_t v){ *(volatile uint32_t*)(uintptr_t)(0xf2980000u+o)=__builtin_bswap32(v); __asm__ volatile("dsb sy":::"memory"); }
static uint64_t ticks(void){ uint64_t t; __asm__ volatile("isb; mrs %0, CNTVCT_EL0":"=r"(t)); return t; }
static uint64_t hz;
#define US(n) (hz*(uint64_t)(n)/1000000u)

#define DEVS 8u
#define SLOTS 12u
#define DESC 768u
enum { D_FREE, D_SEEN, D_KNOWN, D_OTHER };       /* seen on a channel; asked; asked and nothing for us */
static struct dev {
    uint8_t state,addr,hub,port,low,split,fails,mps0,nokeys,dd[18];
    uint8_t pid[16];                             /* what the driver expects next from each endpoint */
} devs[DEVS];
static struct slot {                             /* one interface */
    uint8_t used,dev,itf,ep,tog,proto,report,xpad,xslot,errs;
    uint16_t mps,ms,dlen; uint64_t next;
    struct { uint8_t any,id,ids; uint16_t mods,keys,nkeys,bits,nbits,first; } k;
    uint8_t desc[DESC];
} slots[SLOTS];
int frf_lend_on;
volatile uint32_t frf_lend_count[4];             /* taken, given back, reports, failed asks: for the log and the tests */
volatile int frf_lend_active,frf_lend_keyboards;
volatile uint32_t frf_lend_why;                  /* the last ask that failed: step, HCINT; 1: channel 7 was not free */
static uint32_t hcint;
static uint8_t dma[512] __attribute__((aligned(64)));
static uint32_t dma_bus;
static uint32_t was_sum,last_ms,again_ms,paused_ms,os_exec,os_ms;
static int gone,os_ran; static uint32_t alive_ms,tick_ms;
static volatile uint32_t moves,naks,errs;
volatile int frf_lend_show;                      /* 1: the menu is to come up and say how it went, 2: no longer */

static void flush(void)
{
    for(uintptr_t p=(uintptr_t)dma;p<(uintptr_t)dma+sizeof dma;p+=64u)__asm__ volatile("dc civac, %0"::"r"(p));
    __asm__ volatile("dsb sy":::"memory");
}
/* ---- the driver's channels */
static int driver_moved(void)
{
    uint32_t s=R(0x008u)*31u+(R(0x440u)&0x1005u);
    for(unsigned c=0;c<7u;c++)s=((s<<5)|(s>>27))^R(HC(c,0))^(R(HC(c,0x10))*3u)^(R(HC(c,8))*7u);
    if(s==was_sum)return 0;
    was_sum=s; return 1;
}
/* AmigaOS's own pulse. A game can leave the ROM's driver with a transfer that never ends (a MIDI interface always has
 * one): its channels are then never still, though nobody is there to serve them. "firm": taken over all the same, with
 * that driver's interrupts held back, until the pulse is there again. */
extern const volatile uint32_t *frf_os_beat_at(uint32_t);
static const volatile uint32_t *beat_at; static uint32_t beat_was,beat_ms; static int firm;
volatile uint32_t frf_lend_firm;                 /* how often, for the tests */
static uint32_t patience(void){ return alive_ms<30000u?4000u:1500u; }     /* a system that still starts stands still for longer */
/* A game started straight away - from a floppy, say - is there long before AmigaOS has used its driver for five seconds. Then
 * the machine must have been without AmigaOS for longer: its ExecBase or its interrupts gone for 3 s, or all quiet for 8. */
static uint32_t sign_ms;
static int long_gone(uint32_t ms)
{
    extern void frf_os_signs(uint32_t*,int*); uint32_t x; int irqs;
    frf_os_signs(&x,&irqs);
    if(!beat_at || (x==os_exec && irqs))sign_ms=ms;
    return beat_at && ms-beat_ms>=3000u && (ms-sign_ms>=3000u || ms-beat_ms>=8000u);
}
static int beat(void){ if(!beat_at || *beat_at==beat_was)return 0; beat_was=*beat_at; return 1; }
static int back(void){ if(!gone && (firm?beat():driver_moved()))gone=1; return gone; }
static void deaf(void);
static void forget(void){ for(unsigned i=0;i<DEVS;i++)devs[i].state=D_FREE; deaf(); }
static void saw(uint32_t c,uint32_t s,uint32_t t)
{
    const uint8_t a=(uint8_t)((c>>22)&127u),ep=(uint8_t)((c>>11)&15u),split=(uint8_t)(s>>31);
    const uint8_t hub=split?(uint8_t)((s>>7)&127u):0u,port=split?(uint8_t)(s&127u):0u,low=(uint8_t)((c>>17)&1u);
    struct dev *d=0;
    if(!a)return;
    for(unsigned i=0;i<DEVS;i++)if(devs[i].state && devs[i].addr==a)d=&devs[i];
    if(d && (d->hub!=hub || d->port!=port || d->split!=split || d->low!=low))d->state=D_FREE,d=0;
    if(!d)deaf();
    if(!d){
        if(split)for(unsigned i=0;i<DEVS;i++)if(devs[i].state && devs[i].hub==hub && devs[i].port==port && devs[i].split)devs[i].state=D_FREE;
        for(unsigned i=0;i<DEVS && !d;i++)if(!devs[i].state)d=&devs[i];
        if(!d)return;
        memset(d,0,sizeof *d);
        d->state=D_SEEN; d->addr=a; d->hub=hub; d->port=port; d->split=split; d->low=low;
    }
    if(((c>>18)&3u)==3u && (c&0x8000u)){          /* an interrupt endpoint, in */
        d->pid[ep]=(uint8_t)(1u+((t>>30)&1u));    /* DATA0 is 0, DATA1 is 2 */
    }
}
static void listen(void),aimed(uint32_t,uint32_t,uint32_t);
static void watch(void)
{
    /* Behind a high speed root (the Pi 3's own hub) only a channel at work tells the truth: when a poll is over the ROM's
     * driver clears HCSPLT and leaves HCCHAR, and a keyboard behind the hub would look like one on the root port. */
    static uint32_t cw[6]; static uint64_t at[6];
    const uint64_t now=ticks(); const int high=!(R(0x440u)&(3u<<17));
    for(unsigned n=0;n<6u;n++){
        const uint32_t c=R(HC(n,0)),s=R(HC(n,4)),t=R(HC(n,0x10)),m=R(HC(n,0x14));
        if(R(HC(n,0))!=c || !((c>>22)&127u))continue;
        if(!(c>>31)){
            if(high)continue;
            const uint32_t ck=c&~0xe0000000u;
            if(ck!=cw[n]){ cw[n]=ck; at[n]=now; continue; }
            if(now-at[n]<US(30))continue;        /* half programmed, perhaps */
        }
        if(high && !(s>>31) && (c&(1u<<17)))continue;
        saw(c,s,t); aimed(c,t,m);
    }
    listen();
}
/* ---- listening: our hotkeys while AmigaOS runs
 * The controller puts each report into the driver's memory; that is read here, before AmigaOS hears of it, and goes to our
 * keyboard decoder. frf_usb_listen keeps all of it but the hotkeys and the open menu's keys from the Amiga, which has
 * them from its own driver. A keyboard not asked yet is known by its reports: a boot report's reserved byte is 0. */
volatile int frf_usb_listen;                     /* 1: the Amiga has these keys already */
volatile uint32_t frf_listen_keys,frf_listen_ms; /* reports taken, the last one */
volatile int frf_listen_held;
static int keys_report(const struct slot*,const uint8_t*,unsigned,uint8_t[8]);
#define BUFS 6u
static struct buf { uint32_t dma; uint8_t dev,ep,mps,seen,was[16]; } bufs[BUFS];
static void drop_line(const uint8_t *p){ __asm__ volatile("dc civac, %0; dc civac, %1; dsb sy"::"r"(p),"r"(p+15)); }
static int buf_read(uint32_t dma,uint8_t o[16])
{
    const uintptr_t pa=dma&0x3fffffffu; const uint8_t *p=(const uint8_t*)(0xffffff9000000000ull+pa);
    drop_line(p);
    for(unsigned i=0;i<16u;i++)o[i]=*(volatile const uint8_t*)(p+i);
    drop_line(p);                                /* nothing of it stays in the caches: the driver must read the new one */
    return 1;
}
static int boot_like(const uint8_t *b)           /* 1 yes, 0 no telling, -1 no keyboard */
{
    if(b[1])return -1;
    for(unsigned i=2;i<8u;i++){
        if(b[i]>=1u && b[i]<=3u)return 0;
        if(b[i]>0xa4u)return -1;
        for(unsigned k=2;k<i;k++)if(b[i] && b[k]==b[i])return -1;
    }
    return 1;
}
static void heard(const struct buf *u,const uint8_t *b)
{
    struct dev *d=&devs[u->dev]; const struct slot *s=0; uint8_t o[8];
    if(!d->state || d->nokeys)return;
    if(d->state==D_KNOWN){
        for(unsigned i=0;i<SLOTS;i++)if(slots[i].used && slots[i].dev==u->dev && slots[i].ep==u->ep)s=&slots[i];
        if(!s || s->proto!=1u)return;
    }
    if(s && s->report && s->k.any){ if(!keys_report(s,b,u->mps<16u?u->mps:16u,o))return; }
    else{
        const int r=u->mps==8u || s?boot_like(b):-1;
        if(r<0 && !s){ if(d->nokeys++==0u){ d->nokeys=1; if(frf_listen_held){ frf_listen_held=0; frf_native_usb_keyboard_force_release(); } } }
        if(r<=0)return;
        memcpy(o,b,8);
    }
    { extern void frf_raw_key(int); static uint8_t had[8]; int down=0,f12=0;
      for(unsigned i=2;i<8u;i++){ unsigned k=2; while(k<8u && had[k]!=o[i])k++; if(o[i]>=4u && k==8u){ down=1; f12|=o[i]==0x45u; } }
      memcpy(had,o,8); if(down)frf_raw_key(f12); }
    frf_listen_held=0; for(unsigned i=2;i<8u;i++)frf_listen_held|=o[i]>=4u;
    frf_listen_ms=tusb_time_millis_api(); frf_listen_keys++;
    frf_native_usb_keyboard_boot_report(o);
}
static void listen(void)
{
    for(unsigned i=0;i<BUFS;i++)if(bufs[i].dma){
        uint8_t b[16];
        if(!buf_read(bufs[i].dma,b) || !memcmp(b,bufs[i].was,16))continue;
        memcpy(bufs[i].was,b,16);
        heard(&bufs[i],b);
    }
}
static void aimed(uint32_t c,uint32_t t,uint32_t dma)    /* the driver has given an endpoint a place for its next report */
{
    const unsigned mps=c&0x7ffu; struct buf *u=0; unsigned dev=DEVS;
    static unsigned turn;
    if(((c>>18)&3u)!=3u || !(c&0x8000u) || (t&0x7ffffu)<mps || mps<8u || mps>64u || (dma&3u) || !(dma&0x3fffffffu))return;
    for(unsigned i=0;i<DEVS;i++)if(devs[i].state && devs[i].addr==((c>>22)&127u))dev=i;
    if(dev==DEVS || devs[dev].nokeys || devs[dev].state==D_OTHER)return;
    for(unsigned i=0;i<BUFS;i++)if(bufs[i].dma==dma)u=&bufs[i];
    if(u && u->dev==dev && u->ep==((c>>11)&15u)){ u->mps=(uint8_t)mps; return; }
    if(!u){
        const uintptr_t pa=dma&0x3fffffffu;
        if(!pa || mmu_virt2phys((uintptr_t)(0xffffff9000000000ull+pa))!=pa)return;
        for(unsigned i=0;i<BUFS && !u;i++)if(!bufs[i].dma)u=&bufs[i];
        if(!u)u=&bufs[turn++%BUFS];
    }
    u->dma=dma; u->dev=(uint8_t)dev; u->ep=(uint8_t)((c>>11)&15u); u->mps=(uint8_t)mps;
    (void)buf_read(dma,u->was);                  /* what lies there is an old one, or somebody else's */
}
/* ---- channel 7 */
enum { X_OK, X_NAK, X_ERR, X_STALL, X_TGL, X_GONE };
static uint32_t frame(void){ return R(0x408u)&0x3fffu; }
static void halt(void)
{
    if(R(HC(CH,0))>>31){
        W(HC(CH,0),R(HC(CH,0))|(3u<<30));
        for(uint64_t t=ticks();(R(HC(CH,0))>>31) && ticks()-t<US(2000););
    }
    W(HC(CH,8),0xffffffffu); W(HC(CH,4),0u);
}
static uint32_t go(uint32_t chr,uint32_t splt,uint32_t siz)      /* HCINT, or 0: the driver is back, or nothing came */
{
    W(HC(CH,8),0xffffffffu); W(HC(CH,0xc),0u);
    W(HC(CH,4),splt); W(HC(CH,0x10),siz); W(HC(CH,0x14),dma_bus);
    if(back())return 0u;
    if((frame()+1u)&1u)chr|=1u<<29;              /* last: the check takes a while, the microframe is 125 us */
    W(HC(CH,0),chr|(1u<<31));
    for(uint64_t t=ticks();ticks()-t<US(4000);){
        const uint32_t r=R(HC(CH,8));
        if(r&2u){
            W(HC(CH,8),0xffffffffu); hcint=r;
            return (r&0x80u) && (r&0x71u)?r&~0x80u:r;           /* an error beside a handshake is none */
        }
        frf_bt_poll();
        if(back())break;
    }
    halt(); hcint=0xffffu; return 0u;
}
/* one packet. pid: 0 DATA0, 2 DATA1, 3 SETUP. type: 0 control, 3 interrupt */
static int packet(const struct dev *d,unsigned ep,unsigned type,int in,unsigned pid,unsigned mps,unsigned len,unsigned *got)
{
    const unsigned size=in?mps:len;
    uint32_t chr=mps|(ep<<11)|(in?0x8000u:0u)|(type<<18)|((uint32_t)d->addr<<22)|((d->split && type==3u?3u:1u)<<20);
    const uint32_t siz=size|(1u<<19)|(pid<<29),sp=(1u<<31)|(3u<<14)|((uint32_t)d->hub<<7)|d->port;
    if(d->low)chr|=1u<<17;
    for(unsigned tries=0;tries<3u;tries++){
        uint32_t r;
        flush();
        if(!d->split){
            r=go(chr,0u,siz);
        }else{
            if(type==3u)for(uint64_t t=ticks();;){           /* the complete splits must fit into the start split's frame */
                const uint32_t u=frame()&7u;
                if(u==7u || u==0u)break;
                if(ticks()-t>US(3000))return X_ERR;
                frf_bt_poll();
                if(back())return X_GONE;
            }
            r=go(chr,sp,siz);
            if(gone)return X_GONE;
            if(r&0x90u && !(r&0x20u)){ if(r&0x80u)continue; return X_NAK; }     /* the translator is busy */
            if(!(r&0x20u) || (r&0x70cu))continue;
            const uint32_t from=frame()>>3;
            for(unsigned n=0;;n++){
                const uint32_t f=frame();
                for(uint64_t t=ticks();frame()==f && ticks()-t<US(1500);)frf_bt_poll();
                r=go(chr,sp|0x10000u,in?siz:siz&~0x7ffffu);
                if(gone)return X_GONE;
                if(!(r&0x40u) || (r&1u))break;              /* not NYET */
                if(type==3u?(n>=5u || (n>=3u && (frame()>>3)!=from)):n>=60u)return X_NAK;
            }
        }
        if(gone)return X_GONE;
        if(r&1u){
            flush();
            if(got){ const unsigned left=R(HC(CH,0x10))&0x7ffffu; *got=in?(left<size?size-left:0u):len; }
            return X_OK;
        }
        if(r&8u)return X_STALL;
        if(r&0x10u)return X_NAK;
        if(r&0x400u)return X_TGL;
        if(!in && (r&0x60u))return X_OK;
        if(!(r&0x280u) && r)return X_ERR;
    }
    return X_ERR;
}
static int sure(const struct dev *d,int in,unsigned pid,unsigned len,unsigned *got)     /* endpoint 0, for up to 60 ms */
{
    const uint32_t t=tusb_time_millis_api(); int r;
    do r=packet(d,0u,0u,in,pid,d->mps0,len,got); while(r==X_NAK && (uint32_t)(tusb_time_millis_api()-t)<60u);
    return r;
}
static int ask(const struct dev *d,uint8_t type,uint8_t req,uint16_t val,uint16_t idx,void *to,unsigned len)    /* bytes, or -1 */
{
    const uint8_t s[8]={type,req,(uint8_t)val,(uint8_t)(val>>8),(uint8_t)idx,(uint8_t)(idx>>8),(uint8_t)len,(uint8_t)(len>>8)};
    unsigned n=0,pid=2;
    memcpy(dma,s,8);
    if(sure(d,0,3u,8u,0)!=X_OK){ frf_lend_why=0x10000u|hcint; return -1; }
    while((type&0x80u) && n<len){
        unsigned g=0;
        if(sure(d,1,pid,0u,&g)!=X_OK){ frf_lend_why=0x20000u|hcint; return -1; }
        pid^=2u;
        if(g>len-n)g=len-n;
        memcpy((uint8_t*)to+n,dma,g); n+=g;
        if(g<d->mps0)break;
    }
    if(sure(d,(type&0x80u) && len?0:1,2u,0u,0)!=X_OK && !(type&0x80u))return -1;
    return (int)n;
}
/* ---- keyboards in report protocol, bit fields and plain key arrays, brought into the boot report's form */
static void keys_find(struct slot *s)
{
    uint32_t page=0,umin=0,rsize=0,rcount=0,id=0,bit=0; int ids=0;
    memset(&s->k,0,sizeof s->k);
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
                const uint16_t at=(uint16_t)(bit+(ids?8u:0u));
                if((v&2u) && rsize==1u && umin==0xe0u && !s->k.mods){ s->k.mods=(uint16_t)(at+1u); s->k.any=1; s->k.id=(uint8_t)id; }
                else if((v&2u) && rsize==1u && rcount>=8u && !s->k.nbits){ s->k.bits=at; s->k.nbits=(uint16_t)rcount; s->k.first=(uint16_t)umin; s->k.any=1; s->k.id=(uint8_t)id; }
                else if(!(v&2u) && rsize==8u && !s->k.nkeys){ s->k.keys=at; s->k.nkeys=(uint16_t)rcount; s->k.any=1; s->k.id=(uint8_t)id; }
            }
            bit+=rsize*rcount; umin=0; break;
        case 0x90: case 0xb0: case 0xa0: case 0xc0: umin=0; break;
        }
    }
    s->k.ids=(uint8_t)ids;
    if(!s->k.nkeys && !s->k.nbits)s->k.any=0;
}
static int keys_report(const struct slot *s,const uint8_t *b,unsigned len,uint8_t o[8])
{
    unsigned n=2;
    if(s->k.ids && (!len || b[0]!=s->k.id))return 0;
#define BIT(at) ((unsigned)(at)/8u<len && ((b[(at)/8u]>>((at)&7u))&1u))
    memset(o,0,8);
    if(s->k.mods)for(unsigned i=0;i<8u;i++)if(BIT(s->k.mods-1u+i))o[0]|=(uint8_t)(1u<<i);
    for(unsigned i=0;i<s->k.nkeys;i++){ const unsigned a=s->k.keys/8u+i; if(a<len && b[a] && n<8u)o[n++]=b[a]; }
    for(unsigned i=0;i<s->k.nbits;i++)if(BIT(s->k.bits+i) && s->k.first+i>=4u && s->k.first+i<0xe0u && n<8u)o[n++]=(uint8_t)(s->k.first+i);
#undef BIT
    return 1;
}
/* ---- what the decoders ask */
int frf_lend_device(uint8_t a,void *to)
{
    if(!a || a>DEVS || devs[a-1u].state!=D_KNOWN)return 0;
    memcpy(to,devs[a-1u].dd,18); return 1;
}
int frf_lend_vid_pid(uint8_t a,uint16_t *v,uint16_t *p)
{
    uint8_t d[18];
    if(!frf_lend_device(a,d)){ *v=*p=0; return 0; }
    *v=(uint16_t)(d[8]|(d[9]<<8)); *p=(uint16_t)(d[10]|(d[11]<<8)); return *v!=0;
}
unsigned frf_lend_protocol(uint8_t i){ return i<SLOTS && slots[i].used?slots[i].proto:0u; }
unsigned frf_lend_report_mode(uint8_t i){ return i<SLOTS && slots[i].used?slots[i].report:0u; }
/* ---- devices */
static void deaf(void)
{
    for(unsigned i=0;i<BUFS;i++)bufs[i].dma=0;
    if(frf_listen_held){ frf_listen_held=0; frf_native_usb_keyboard_force_release(); }
}
static void drop(unsigned dev){ for(unsigned i=0;i<SLOTS;i++)if(slots[i].dev==dev)slots[i].used=0; }
static struct slot *slot_new(unsigned dev,uint8_t itf)
{
    for(unsigned i=0;i<SLOTS;i++)if(!slots[i].used){
        memset(&slots[i],0,sizeof slots[i]); slots[i].used=1; slots[i].dev=(uint8_t)dev; slots[i].itf=itf; return &slots[i];
    }
    return 0;
}
static int identify(unsigned n)                  /* 0: no answer */
{
    static uint8_t c[1024];
    struct dev *d=&devs[n]; uint8_t dd[18],x; unsigned total,found=0,xs=0; struct slot *s=0;
    uint16_t vid,pid; int hs=!d->split && !(R(0x440u)&(3u<<17));
    d->mps0=d->low?8u:64u;
    if(ask(d,0x80,6,0x100,0,dd,8)<8)return 0;
    d->mps0=dd[7]; if(d->mps0!=8u && d->mps0!=16u && d->mps0!=32u)d->mps0=64u;
    if(ask(d,0x80,6,0x100,0,dd,18)<18)return 0;
    if((d->state==D_KNOWN || d->state==D_OTHER) && !memcmp(dd,d->dd,18))return 1;       /* the one we know */
    drop(n); memcpy(d->dd,dd,18); d->state=D_OTHER;
    if(dd[4]==9u)return 1;
    vid=(uint16_t)(dd[8]|(dd[9]<<8)); pid=(uint16_t)(dd[10]|(dd[11]<<8));
    if(ask(d,0x80,6,0x200,0,c,9)<9){ d->state=D_SEEN; return 0; }
    total=c[2]|((unsigned)c[3]<<8); if(total>sizeof c)total=sizeof c;
    { const int g=ask(d,0x80,6,0x200,0,c,total); if(g<9){ d->state=D_SEEN; return 0; } total=(unsigned)g; }
    for(unsigned i=0;i+1u<total && c[i]>=2u && i+c[i]<=total;i+=c[i]){
        const uint8_t *b=c+i;
        if(b[1]==4u && b[0]>=9u){
            s=0;
            if(b[3])continue;
            const int kind=frf_xpad_interface_kind(vid,pid,b[2],b[5],b[6],b[7]);
            if(b[5]!=3u && kind!=1 && kind!=2 && kind!=4)continue;
            s=slot_new(n,b[2]); if(!s)break;
            s->xpad=b[5]==3u?0u:(uint8_t)kind; s->proto=b[5]==3u?b[7]:0u; s->report=b[5]!=3u || b[6]!=1u?1u:2u;
            if(kind==4)s->xslot=(uint8_t)xs++;
        }else if(b[1]==0x21u && s && !s->xpad && b[0]>=9u){
            s->dlen=(uint16_t)(b[7]|(b[8]<<8)); if(s->dlen>DESC)s->dlen=DESC;
        }else if(b[1]==5u && s && b[0]>=7u && (b[3]&3u)==3u){
            const unsigned iv=b[6]?b[6]:1u;
            if((b[2]&0x80u) && !s->ep){
                s->ep=b[2]&15u; s->mps=(uint16_t)((b[4]|(b[5]<<8))&0x7ffu); s->ms=(uint16_t)(hs?(iv>4u?1u<<(iv>10u?6u:iv-4u):1u):iv);
                if(s->ms>10u)s->ms=10u;
                if(s->mps>sizeof dma || !s->mps)s->ep=0;
            }else if(!(b[2]&0x80u) && s->xpad==2u)s->errs=b[2]&15u;     /* kept here until the pad is woken */
        }
    }
    x=0;
    if(ask(d,0x80,8,0,0,&x,1)==1 && !x){          /* the driver has no use for it: ours has */
        int any=0; for(unsigned i=0;i<SLOTS;i++)any|=slots[i].used && slots[i].dev==n && slots[i].ep;
        if(any)(void)ask(d,0,9,c[5],0,0,0);
    }
    for(unsigned i=0;i<SLOTS;i++){
        s=&slots[i];
        if(!s->used || s->dev!=n)continue;
        if(!s->ep){ s->used=0; continue; }
        if(s->xpad==2u && s->errs){
            static const uint8_t on[5]={0x05,0x20,0x00,0x01,0x00};
            memcpy(dma,on,5); (void)packet(d,s->errs,3u,0,0u,s->mps,5u,0);
        }
        s->errs=0;
        if(!s->xpad){
            const int g=s->dlen?ask(d,0x81,6,0x2200,s->itf,s->desc,s->dlen):0;
            s->dlen=(uint16_t)(g>0?g:0);
            if(s->report==2u){ x=1; if(ask(d,0xa1,3,0,s->itf,&x,1)!=1)x=1; s->report=x?1u:0u; }
            keys_find(s);
            if(s->k.any && s->proto!=2u)s->proto=1;
        }
        found++;
    }
    if(found && !gone)d->state=D_KNOWN;
    kprintf("[USB] while AmigaOS stands still: %04x:%04x at %u, %u interfaces\n",vid,pid,d->addr,found);
    return 1;
}
static void give(void)
{
    if(!frf_lend_active)return;
    frf_lend_active=0; frf_lend_keyboards=0;
    for(unsigned i=0;i<BUFS;i++)bufs[i].dma=0;
    for(unsigned i=0;i<SLOTS;i++)if(slots[i].used && !slots[i].xpad && devs[slots[i].dev].state==D_KNOWN)
        tuh_hid_umount_cb((uint8_t)(slots[i].dev+1u),(uint8_t)i);
    for(unsigned i=0;i<DEVS;i++)frf_xpad_lend_close((uint8_t)(i+1u));
    frf_lend_count[1]++; frf_usb_listen=1;
}
static void mount(unsigned dev)
{
    for(unsigned i=0;i<SLOTS;i++){
        struct slot *s=&slots[i];
        if(!s->used || s->dev!=dev || devs[dev].state!=D_KNOWN)continue;
        const uint8_t a=(uint8_t)(dev+1u);
        s->tog=devs[dev].pid[s->ep&15u]==2u; s->next=0; s->errs=0;
        if(s->xpad){
            uint16_t v,p; (void)frf_lend_vid_pid(a,&v,&p);
            frf_xpad_lend_open(a,s->itf,s->xpad,s->xslot,v,p);
        }else{
            if(s->proto==1u)frf_lend_keyboards++;
            tuh_hid_mount_cb(a,(uint8_t)i,s->desc,s->dlen);
        }
    }
}
/* the driver can have stopped between the two halves of a split: the hub's translator then keeps its buffer and has no
 * room for ours. Clear it, for a hub with one translator and for one with one a port. */
static void hub_reset_tt(const struct dev *d)
{
    struct dev h; if(!d->split || !d->hub)return;
    memset(&h,0,sizeof h); h.addr=d->hub; h.mps0=64u;
    (void)ask(&h,0x23,9,0,1,0,0);
    if(!gone && d->port!=1u)(void)ask(&h,0x23,9,0,d->port,0,0);
}
static void ask_who(unsigned i)
{
    struct dev *d=&devs[i];
    if(identify(i)){ d->fails=0; return; }
    if(gone)return;
    { const uint32_t why=frf_lend_why; hub_reset_tt(d); frf_lend_why=why; if(gone)return; }
    if(!d->fails){ if(identify(i))return; if(gone)return; }
    d->fails++; frf_lend_count[3]++;
    if(d->state!=D_SEEN){ drop(i); d->state=D_SEEN; }
}
static void take(void)
{
    if((R(HC(CH,0))>>31) || !(R(0x008u)&0x20u)){ frf_lend_why=1; return; }  /* a second sound stream has it; or no DMA */
    gone=0;
    for(unsigned i=0;i<DEVS && !gone;i++)if(devs[i].state){ devs[i].fails=0; ask_who(i); }
    if(gone){ halt(); gone=0; last_ms=tusb_time_millis_api(); return; }
    frf_lend_active=1; frf_lend_count[0]++; frf_usb_listen=0; frf_listen_held=0;
    for(unsigned i=0;i<DEVS;i++)mount(i);
}
static void firm_off(void)
{
    if(!firm)return;
    halt(); firm=0; W(0x008u,R(0x008u)|1u); beat_ms=tusb_time_millis_api();
}
static void read_one(void)
{
    static unsigned turn; const uint64_t now=ticks();
    for(unsigned k=1;k<=SLOTS;k++){
        const unsigned i=(turn+k)%SLOTS; struct slot *s=&slots[i]; unsigned got=0;
        if(!s->used || now<s->next || devs[s->dev].state!=D_KNOWN || s->errs>50u)continue;
        turn=i; s->next=now+US(1000u*s->ms);
        const int r=packet(&devs[s->dev],s->ep,3u,1,s->tog?2u:0u,s->mps,0u,&got);
        if(r==X_ERR || r==X_STALL){ s->errs++; errs++; }
        if(r==X_NAK)naks++;
        if(r==X_TGL){ s->tog^=1u; s->next=0; }     /* the device went on: its next one fits */
        if(r!=X_OK)return;
        s->tog^=1u; s->errs=0; frf_lend_count[2]++;
        { uint8_t b[512],o[8]; const uint8_t a=(uint8_t)(s->dev+1u);
          memcpy(b,dma,got);
          if(s->xpad)frf_xpad_lend_report(a,s->itf,b,(uint16_t)got);
          else if(s->proto==1u && s->report && s->k.any){ if(keys_report(s,b,got,o))tuh_hid_report_received_cb(a,(uint8_t)i,o,8u); }
          else tuh_hid_report_received_cb(a,(uint8_t)i,b,(uint16_t)got); }
        return;
    }
}
void frf_lend_begin(void)
{
    __asm__ volatile("mrs %0, CNTFRQ_EL0":"=r"(hz));
    dma_bus=(uint32_t)(uintptr_t)tusb_app_virt_to_phys(dma);
    last_ms=tusb_time_millis_api(); frf_lend_on=1; frf_usb_listen=1;
}
/* AmigaOS is gone, and no key has come through ours: say how far it got. The first report, or AmigaOS, takes it away */
static void notice(uint32_t ms,int os)
{
    static uint32_t since,had; static int shown;
    extern volatile int frf_paused;
    if(os || !os_ran || alive_ms<5000u || frf_paused){     /* not while it starts, or starts again */
        since=ms; had=frf_lend_count[2]+naks;
        if(shown){ shown=0; frf_lend_show=2; }
        return;
    }
    if(frf_lend_keyboards && frf_lend_count[2]+naks!=had){           /* the keyboard answers, if only with "nothing new" */
        if(shown){ shown=0; frf_lend_show=2; }
        return;
    }
    if(!shown && ms-since>5000u){ shown=1; frf_lend_show=1; }
}
void frf_lend_step(void)
{
    extern volatile int frf_paused; extern void frf_pause(int); extern int frf_boot_holding(void);
    const uint32_t ms=tusb_time_millis_api();
    if(!dma_bus)return;
    { extern int frf_native_usb_reboot_requested(void); extern void aga_reboot(int);
      if(frf_native_usb_reboot_requested())aga_reboot(0); }     /* Ctrl Shift F11 */
    /* a pause the keys could never end is none */
    if(!frf_paused || frf_lend_keyboards)paused_ms=ms;
    else if(ms-paused_ms>4000u)frf_pause(0);
    notice(ms,0);
    if((R(0x440u)&5u)!=5u){ give(); forget(); os_ran=0; alive_ms=0; last_ms=beat_ms=ms; firm=0; beat_at=0; return; }      /* the port is off or in reset */
    if(beat() || (firm && gone)){ beat_ms=ms; if(firm){ firm_off(); gone=1; } }
    const int early=alive_ms<5000u && !long_gone(ms);
    if(!firm && !frf_lend_active && beat_at && !early && ms-beat_ms>=patience() && ms-last_ms<250u && !frf_boot_holding()){
        W(0x008u,R(0x008u)&~1u); firm=1; frf_lend_firm++;
        if(R(HC(CH,0))>>31)halt();
        take(); if(!frf_lend_active)firm_off();
        return;
    }
    if(gone || (!firm && driver_moved())){
        if(gone)halt();
        gone=0; give(); last_ms=ms; watch(); moves++;
        { extern void frf_os_signs(uint32_t*,int*); int irqs; uint32_t x; frf_os_signs(&x,&irqs);
          const volatile uint32_t *const p=irqs?frf_os_beat_at(x):0;
          if(p && p!=beat_at){ beat_at=p; beat_was=*p; beat_ms=ms; }
          if(irqs && x && (p || !beat_at) && (!beat_at || ms-beat_ms<600u)){
              os_exec=x;
              os_ran=1; os_ms=ms; notice(ms,1);
              if(ms-tick_ms>=20u){ if(alive_ms<30000u)alive_ms+=20u; tick_ms=ms; }
          } }
        return;
    }
    if(!frf_lend_active){
        extern void frf_os_signs(uint32_t*,int*);
        /* never while AmigaOS only pauses for breath: asking the devices then would break what its driver has begun - a mouse
         * just plugged in, say. It must have run its driver for a while, and be gone, or be quiet for long. */
        uint32_t wait=4000u,exec; int irqs;
        frf_os_signs(&exec,&irqs);
        if(beat_at?ms-beat_ms<(exec==os_exec && irqs?patience():400u) && !frf_paused:exec==os_exec && irqs && !frf_paused && !frf_boot_holding())os_ms=ms;
        if(frf_boot_holding())os_ms=beat_ms=ms;
        watch();
        if(ms-os_ms>=200u)wait=250u;                                       /* it does not run */
        if(early)return;
        if(ms-last_ms<wait || ms-again_ms<20u)return;
        again_ms=ms;
        for(unsigned i=0;i<DEVS;i++)if(devs[i].state){ take(); break; }
        return;
    }
    if(ms-again_ms>700u)for(unsigned i=0;i<DEVS;i++)if(devs[i].state==D_SEEN && devs[i].fails && (devs[i].fails<6u || (!frf_lend_keyboards && ms-again_ms>4000u))){
        again_ms=tusb_time_millis_api(); ask_who(i);
        if(gone)return;                          /* the next step gives back */
        mount(i); return;
    }
    read_one();
}
/* for the menu (core 3): devices read of devices seen, times taken, reports, asks without answer, where the last one ended */
static char *put(char *p,const char *t,uint32_t v,unsigned base)
{
    char d[12]; unsigned n=0;
    while(*t)*p++=*t++;
    do d[n++]="0123456789abcdef"[v%base]; while((v/=base) && n<12u);
    while(n)*p++=d[--n];
    *p=0; return p;
}
const char *frf_lend_text(void)
{
    static char o[2][112]; static unsigned k; unsigned seen=0,ok=0; char *p;
    for(unsigned i=0;i<DEVS;i++){ seen+=devs[i].state!=D_FREE; ok+=devs[i].state==D_KNOWN; }
    k^=1u; p=o[k];
    p=put(p,"USB: ",ok,10); p=put(p,"/",seen,10); p=put(p," T",frf_lend_count[0],10); p=put(p," R",frf_lend_count[2],10);
    p=put(p," F",frf_lend_count[3],10); p=put(p," ",frf_lend_why,16); p=put(p," N",naks,10); p=put(p," E",errs,10); (void)put(p," M",moves%1000u,10);
    return o[k];
}
