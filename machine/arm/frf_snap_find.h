/* Finding a running WHDLoad game in the guest's Fast RAM, without any helper
 * program on the Amiga side. Pure logic: no I/O, all guest access through the
 * checked reader. SPDX-License-Identifier: GPL-2.0-only
 *
 * WHDLoad's own blocks start 8 bytes below a 4 KB page with [own address]
 * [size] and end on a page (AGA-STORM 1.123, measured). Exec's free lists are
 * frozen while the game runs, so whatever lies between two free chunks is
 * allocated now: nothing left behind by an earlier game is taken for this one.
 */
#ifndef FRF_SNAP_FIND_H
#define FRF_SNAP_FIND_H
#include <stdint.h>
#include <stddef.h>
#define FS_HDRS     8u
#define FS_BLOCKS   128u
#define FS_BIG      (32u<<20)       /* a reservation of WHDLoad's, never game state */
#define FS_OWNED    8u
typedef int (*fs_read_fn)(uint32_t addr,uint32_t *v);   /* guest long, any even address; 0 = not RAM */
typedef int (*fs_map_fn)(uint32_t addr,uint32_t bytes); /* whole range is Fast RAM */
struct fs_region { uint32_t hdr,lo,hi; };
struct fs_block { uint32_t addr,bytes; };
struct fs_game {
    uint32_t slave,exp,base,ident;          /* ident: the slave's fixed header */
    uint32_t n,bytes;
    struct fs_block own[FS_OWNED];          /* slave, ExpMem, Kickstart: sorted by address */
};
enum { FS_OK=0, FS_NO_LIST=-1, FS_NO_GAME=-2, FS_AMBIGUOUS=-3, FS_TOO_MANY=-4 };

/* While AmigaOS is alive: Exec's Fast RAM headers. They never move, so they
 * are remembered for when a game has overwritten location 4. A Kickstart that
 * WHDLoad emulates has headers too, but its memory lies inside a region that
 * is already known. Returns the number of known regions. */
static inline unsigned fs_learn(fs_read_fn rd,fs_map_fn map,struct fs_region *r,unsigned n)
{
    uint32_t eb,chk,node,last;
    /* ExecBase is only word aligned as a rule: rd takes any even address */
    if(!rd(4,&eb)||eb<0x100u||eb>0xfffffe00u||(eb&1u)||!rd(eb+38,&chk)||chk!=~eb)return n;
    if(!rd(eb+20,&chk)||(chk>>16)<33||(chk>>16)>60)return n;
    uint32_t list=eb+322;
    if(!rd(list,&node))return n;
    last=list;
    struct fs_region t[FS_HDRS];
    unsigned k=0;
    for(unsigned i=0;i<32;i++){
        uint32_t next,back,type,attr,lo,hi;
        if(node==list+4){                               /* the tail: a sane list */
            for(unsigned j=0;j<k;j++){
                unsigned m,skip=0;
                for(m=0;m<n;m++){
                    if(r[m].hdr==t[j].hdr){r[m]=t[j];skip=1;break;}
                    if(t[j].lo>=r[m].lo&&t[j].hi<=r[m].hi){skip=1;break;}   /* emulated Kickstart */
                }
                if(!skip&&n<FS_HDRS)r[n++]=t[j];
            }
            return n;
        }
        if(!node||(node&1u)||node>0xffffffe0u||!rd(node,&next)||!rd(node+4,&back)||back!=last||
           !rd(node+8,&type)||(type>>24)!=10u||!rd(node+12,&attr)||
           !rd(node+20,&lo)||!rd(node+24,&hi)||hi<=lo)return n;
        if((attr&4u)&&!(attr&2u)&&lo>=0x01000000u&&k<FS_HDRS&&map(lo,hi-lo))
            t[k++]=(struct fs_region){node,lo,hi};
        last=node;node=next;
    }
    return n;
}
struct fs_scan { struct fs_block *b; unsigned n; };
static inline int fs_gap(fs_read_fn rd,uint32_t pos,uint32_t end,struct fs_scan *s)
{
    uint64_t p=(((uint64_t)pos+8+4095)&~4095ull)-8;
    while(p+16<=end){
        uint32_t a,b;
        if(!rd((uint32_t)p,&a)||!rd((uint32_t)p+4,&b))return 0;
        if(a==(uint32_t)p&&b>8&&p+b<=end&&!((p+b)&4095u)){
            if(b<FS_BIG){
                if(s->n>=FS_BLOCKS)return 0;
                s->b[s->n++]=(struct fs_block){(uint32_t)p,b};
            }
            p+=(uint64_t)b+4088;
        }else p+=4096;
    }
    return 1;
}
static inline int fs_blocks(fs_read_fn rd,const struct fs_region *r,unsigned nr,struct fs_scan *s)
{
    unsigned good=0;
    s->n=0;
    for(unsigned i=0;i<nr;i++){
        uint32_t c,lo,hi,prev=r[i].lo;
        if(!rd(r[i].hdr+16,&c)||!rd(r[i].hdr+20,&lo)||!rd(r[i].hdr+24,&hi)||
           lo!=r[i].lo||hi!=r[i].hi)continue;
        int ok=1;unsigned guard=0;
        while(c){
            uint32_t next,b;
            if((c&7u)||c<prev||c>hi-8||++guard>65536u||!rd(c,&next)||!rd(c+4,&b)||b<8||b>hi-c){ok=0;break;}
            if(c>prev&&!fs_gap(rd,prev,c,s))return FS_TOO_MANY;
            prev=c+b;c=next;
        }
        if(!ok)return FS_NO_LIST;
        if(prev<hi&&!fs_gap(rd,prev,hi,s))return FS_TOO_MANY;
        good++;
    }
    return good?FS_OK:FS_NO_LIST;
}
static inline int fs_in(const struct fs_block *b,uint32_t a){return a-b->addr>=8u&&a-b->addr<b->bytes;}
static inline int fs_owns(const struct fs_game *g,uint32_t a)
{
    for(unsigned i=0;i<g->n;i++)if(fs_in(&g->own[i],a))return 1;
    return 0;
}
static inline void fs_own(struct fs_game *g,struct fs_block b)
{
    unsigned i;
    for(i=0;i<g->n;i++)if(g->own[i].addr==b.addr)return;
    if(g->n>=FS_OWNED)return;
    for(i=g->n;i&&g->own[i-1].addr>b.addr;i--)g->own[i]=g->own[i-1];
    g->own[i]=b;g->n++;g->bytes+=b.bytes;
}
static inline int fs_game_at(fs_read_fn rd,const struct fs_scan *s,unsigned at,uint32_t slave,
                             uint32_t chip_bytes,struct fs_game *g)
{
    uint32_t base,exp,v,h=2166136261u;
    if(!rd(slave+16,&base)||!rd(slave+32,&exp)||base<0x400u||base>chip_bytes||(base&1u))return 0;
    *g=(struct fs_game){.slave=slave,.exp=exp,.base=base};
    for(uint32_t i=0;i<48;i+=4){
        if(i==32)continue;                              /* where ExpMem landed this time */
        if(!rd(slave+i,&v))return 0;
        h=(h^v)*16777619u;
    }
    g->ident=h;
    fs_own(g,s->b[at]);
    if(exp){
        unsigned i;
        /* ExpMem starts at the page, 8 bytes into its block */
        for(i=0;i<s->n&&!fs_in(&s->b[i],exp);i++);
        if(i<s->n)fs_own(g,s->b[i]);
        else if(exp>=chip_bytes)return 0;
    }
    for(unsigned i=0;i<s->n;i++)
        if(s->b[i].bytes>=0x40000u&&s->b[i].bytes<=0x101008u&&rd(s->b[i].addr+8,&v)&&v==0x11144EF9u)
            fs_own(g,s->b[i]);
    return 1;
}
/* cap: bigger blocks are not searched for a slave (they are slow to go through) */
static inline int fs_find_in(fs_read_fn rd,const struct fs_region *r,unsigned nr,struct fs_scan *s,
                          uint32_t chip_bytes,uint32_t pc,struct fs_game *g,uint32_t cap)
{
    if(!nr)return FS_NO_LIST;
    int e=fs_blocks(rd,r,nr,s);
    if(e)return e;
    unsigned found=0,here=0;
    for(unsigned i=0;i<s->n;i++){
        uint32_t end=s->b[i].addr+s->b[i].bytes;
        if(s->b[i].bytes>cap)continue;
        for(uint32_t a=s->b[i].addr+8;a+0x40<=end;a+=4){
            uint32_t v,w;
            struct fs_game t;
            if(!rd(a,&v))return FS_NO_LIST;
            if(v!=0x70FF4E75u||!rd(a+4,&v)||!rd(a+8,&w)||v!=0x5748444Cu||w!=0x4F414453u)continue;
            if(!fs_game_at(rd,s,i,a,chip_bytes,&t))continue;
            int in=fs_owns(&t,pc);
            if(in)here++;
            if(!found||(in&&here==1))*g=t;
            found++;
        }
    }
    if(!found)return FS_NO_GAME;
    if(found>1&&here!=1)return FS_AMBIGUOUS;
    return FS_OK;
}
static inline int fs_find(fs_read_fn rd,const struct fs_region *r,unsigned nr,struct fs_scan *s,
                          uint32_t chip_bytes,uint32_t pc,struct fs_game *g)
{ return fs_find_in(rd,r,nr,s,chip_bytes,pc,g,~0u); }
#endif
