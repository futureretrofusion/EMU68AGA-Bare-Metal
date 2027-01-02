/* SPDX-License-Identifier: GPL-2.0-only
 * USB drives for AmigaOS: up to 8 units (drives, partitions of a card reader, several LUNs) on the FRUM board.
 * Same unit handling as the Pi 5 build (u_core.c), here on top of TinyUSB. CPU1 owns all of it.
 * One SCSI command runs at a time; nothing in here waits, so a slow drive never holds up keyboard or mouse.
 */
#undef _FORTIFY_SOURCE
#include <stdint.h>
#include <string.h>
#include "tusb.h"
#include "class/msc/msc_host.h"
#include "../frf_usb_mass.h"
#include "frf_files.h"
#include "frf_folder_image.h"

extern volatile struct frf_um_shared *frf_um_host;
extern void kprintf(const char *fmt,...);
extern uint32_t tusb_time_millis_api(void);
extern void frf_msch_abort(uint8_t daddr);
extern uint32_t frf_msch_transferred(uint8_t daddr);

#define NONE 0xffu
struct unit { uint8_t used,addr,lun,rmb,wp,step,tries,bad,rdb,errs,hdf,boot,fat; uint32_t cap,ncap,change,next; };
static struct unit un[FRF_UM_MAX_UNITS];
static struct { uint8_t on,done,addr,aborted; int res; uint32_t len,got,tag,end; } op;
static uint8_t buf[FRF_UM_MAX_SECTORS*FRF_UM_SECTOR_SIZE] __attribute__((aligned(64)));
static uint8_t umod=1,uwho=NONE,sync_unit=NONE,fr_on,fr_try,fr_wr,drives;
static uint32_t fr_seq,fr_lba,fr_n,fr_u,fr_p,fr_pos,fr_cnt,last_io,sync_at,units_due,begun,newest;

/* Hard disk files on a FAT drive (frf_files.c finds and follows them): units of their own, a list of places on the drive
 * that holds the file. One without a partition table gets one made up in front: 64 blocks that are not in the file. */
#define FOLDERS  3u                        /* at the end: boot volumes for folders on a FAT drive, in memory (amiga/usbfolder) */
#define PART76   (FRF_FILES_HDFS+4u)
#define HDFS     (PART76+FOLDERS)
/* before them four: Amiga partitions (type 76) of a card made for Emu68 or PiStorm */
#define HDF_EXT  4096u
#define HDF_HEAD 64u
static uint8_t folder[FOLDERS][65536];
static const char *part_name;                                   /* for the next frf_hdf_end, instead of HDF0 */
static struct { uint8_t on,unit,parent,plain; uint32_t n; unsigned ne; struct { uint32_t at,lba,n; } e[HDF_EXT]; uint32_t head[2][128]; } hd[HDFS];

/* the menu's own reads (frf_files.c), in turn with the Amiga's: 1 asked, 2 running, 3 there, 4 failed */
static struct { uint8_t on,tries; unsigned unit; uint32_t lba,n; } hf;
static uint32_t media_count;

static int due(uint32_t t){ return (int32_t)(tusb_time_millis_api()-t)>=0; }
static uint32_t b32(const uint8_t *p){ return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
uint32_t frf_tinyusb_msc_devices(void) { return drives; }
uint32_t frf_tinyusb_msc_capacity(void)
{
    for(unsigned i=0;i<FRF_UM_MAX_UNITS;i++)if(un[i].used && un[i].cap)return un[i].cap;
    return 0;
}
static volatile struct frf_um_shared *board(void)
{
    volatile struct frf_um_shared *s=__atomic_load_n(&frf_um_host,__ATOMIC_ACQUIRE);
    return s && s->magic==FRF_UM_MAGIC ? s : 0;
}
static volatile struct frf_um_extension *ext(volatile struct frf_um_shared *s)
{
    return (volatile struct frf_um_extension*)((volatile uint8_t*)s+FRF_UM_EXT_OFFSET);
}

/* ---- one command: result 1 = good, 2 = check condition, -1 = the transport failed ---- */
static bool op_complete(uint8_t addr,const tuh_msc_complete_data_t *d)
{
    if(!op.on || addr!=op.addr || d->user_arg!=(uintptr_t)op.tag)return true;
    op.got=frf_msch_transferred(addr);
    op.res=d->csw->status==0u?1:d->csw->status==1u?2:-1;
    op.done=1;
    return true;
}
static void op_go(const struct unit *u,const uint8_t *cb,unsigned cl,uint32_t len,int in,unsigned secs)
{
    msc_cbw_t c; memset(&c,0,sizeof c);
    op.tag++;
    c.signature=tu_htole32(MSC_CBW_SIGNATURE); c.tag=tu_htole32(op.tag); c.total_bytes=tu_htole32(len);
    c.dir=in && len?TUSB_DIR_IN_MASK:0u; c.lun=u->lun; c.cmd_len=(uint8_t)cl; memcpy(c.command,cb,cl);
    op.on=1; op.done=0; op.aborted=0; op.addr=u->addr; op.len=len; op.got=0; op.res=0; op.end=tusb_time_millis_api()+secs*1000u;
    if(!tuh_msc_scsi_command(u->addr,&c,len?buf:NULL,op_complete,op.tag)){ op.res=-1; op.done=1; }
}
static int op_poll(void)
{
    if(op.done)return op.res;
    if(due(op.end)){
        if(op.aborted)return -1;                               /* even the reset got no answer */
        op.aborted=1; op.end=tusb_time_millis_api()+3000u; frf_msch_abort(op.addr);
    }
    return 0;
}

/* ---- what the Amiga sees ---- */
uint32_t frf_msc_unit_sectors(unsigned i){ return i<FRF_UM_MAX_UNITS && un[i].used && !un[i].hdf ? un[i].cap : 0u; }
unsigned frf_msc_mounted(void)                                 /* by the driver in the ROM, at the last start */
{
    volatile struct frf_um_shared *s=board();
    return s?((volatile struct frf_um_boot*)((volatile uint8_t*)s+FRF_UM_BOOT_OFFSET))->mounted:0u;
}
/* nothing on its way to a drive, or waiting in one's cache */
int frf_msc_quiet(void){ return !fr_on && sync_unit==NONE && !(op.on && uwho==NONE); }
uint32_t frf_msc_media(void){ return media_count; }
int frf_msc_host_read(unsigned i,uint32_t lba,uint32_t n)
{
    const uint32_t cap=frf_msc_unit_sectors(i);
    if(hf.on || !cap || !n || n>FRF_UM_MAX_SECTORS || lba>=cap || n>cap-lba)return 0;
    hf.unit=i; hf.lba=lba; hf.n=n; hf.tries=0; hf.on=1;
    return 1;
}
/* the data stay until the next round: nothing else starts before they are taken */
int frf_msc_host_poll(const uint8_t **data)
{
    if(hf.on<3u)return 0;
    const int r=hf.on==3u?1:-1; hf.on=0; *data=buf;
    return r;
}
static int settled(void)                                       /* every drive has said what it is, or has had its time to */
{
    for(unsigned i=0;i<FRF_UM_MAX_UNITS;i++){
        const struct unit *u=&un[i];
        if(u->used && !u->hdf && !u->bad && !u->cap && u->tries<12u)return 0;
    }
    return due(newest+1200u);
}
int frf_msc_settled(void){ return begun && due(begun+2500u) && settled(); }
static void units_publish(volatile struct frf_um_shared *s)
{
    extern volatile int frf_usb_now;
    volatile struct frf_um_boot *b=(volatile struct frf_um_boot*)((volatile uint8_t*)s+FRF_UM_BOOT_OFFSET);
    b->ms=tusb_time_millis_api();
    if(!b->ready && !umod && (frf_usb_now || (frf_msc_settled() && frf_files.autodone) || (begun && due(begun+15000u))))b->ready=1;
    b->magic=FRF_UM_BOOT_MAGIC;
    if(!umod && !due(units_due))return;
    units_due=tusb_time_millis_api()+200u; umod=0;
    volatile struct frf_um_extension *e=ext(s); unsigned n=0,rw=0;
    for(unsigned i=0;i<FRF_UM_MAX_UNITS;i++){
        const struct unit *u=&un[i]; volatile struct frf_um_ext_unit *x=&e->units[i]; const uint32_t cap=u->used?u->cap:0u;
        if(u->used)n=i+1u;
        if(cap && !u->wp)rw=1;
        x->present=cap?1u:0u; x->capacity=cap; x->sector_size=FRF_UM_SECTOR_SIZE; x->media_change=u->change;
        x->flags=cap?(u->wp?0u:FRF_UM_UNIT_WRITE)|(u->rdb?FRF_UM_UNIT_RDB:0u)|(u->hdf?FRF_UM_UNIT_HDF:0u)|(u->boot?FRF_UM_UNIT_BOOT:0u)|(u->fat?FRF_UM_UNIT_FAT:0u):0u;
        x->slot=u->used?u->addr:0u; x->lun=u->used?u->lun:0u; x->last_error=u->errs;
    }
    e->version=FRF_UM_EXT_VERSION; e->count=n;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    e->magic=FRF_UM_EXT_MAGIC;
    s->reserved[0]=drives; s->reserved[1]=rw?0x50493457u:0x50493452u;     /* PI4W / PI4R: what usbmass.device looks for */
    s->sector_size=FRF_UM_SECTOR_SIZE; s->capacity=un[0].used?un[0].cap:0u; s->media_change=un[0].change;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    s->present=un[0].used && un[0].cap?1u:0u;
}
static void hdfs_gone(unsigned parent);
static void media(struct unit *u,uint32_t cap)
{
    if(u->cap==cap)return;
    if(!cap && !u->hdf)hdfs_gone((unsigned)(u-un));
    u->cap=cap; u->change++; umod=1; media_count++;
    kprintf("[USB-DISK] unit %u: %u sectors%s%s\n",(unsigned)(u-un),cap,cap&&u->wp?" read-only":"",cap&&u->rdb?" RDB":"");
}
static void fr_done(volatile struct frf_um_shared *s,int ok)
{
    fr_on=0; if(!s)return;
    s->result=ok?fr_n*FRF_UM_SECTOR_SIZE:0xffffffffu; s->completed=fr_seq; ext(s)->request_unit=0u;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&s->state,ok?FRF_UM_DONE:FRF_UM_ERROR,__ATOMIC_RELEASE);
}

/* ---- hard disk files ---- */
void frf_hdf_drop(unsigned k)
{
    if(k>=HDFS || !hd[k].on)return;
    struct unit *u=&un[hd[k].unit]; const unsigned i=hd[k].unit;
    hd[k].on=0; u->cap=0; u->change++; u->used=0; u->hdf=0; umod=1;
    if(fr_on && fr_u==i)fr_done(board(),0);
}
static void hdfs_gone(unsigned parent){ for(unsigned k=0;k<HDFS;k++)if(hd[k].on && hd[k].parent==parent)frf_hdf_drop(k); }
int frf_hdf_begin(unsigned k,unsigned parent)
{
    if(k>=HDFS || parent>=FRF_UM_MAX_UNITS)return 0;
    frf_hdf_drop(k);
    hd[k].parent=(uint8_t)parent; hd[k].ne=0; hd[k].n=0;
    return 1;
}
int frf_hdf_add(unsigned k,uint32_t lba,uint32_t n)
{
    if(hd[k].ne && hd[k].e[hd[k].ne-1u].lba+hd[k].e[hd[k].ne-1u].n==lba)hd[k].e[hd[k].ne-1u].n+=n;
    else{
        if(hd[k].ne==HDF_EXT)return 0;
        hd[k].e[hd[k].ne].at=hd[k].n; hd[k].e[hd[k].ne].lba=lba; hd[k].e[hd[k].ne++].n=n;
    }
    hd[k].n+=n; return 1;
}
static uint32_t hdf_find(unsigned k,uint32_t b,uint32_t *n)     /* where block b of the file is, and how many go on from there */
{
    unsigned lo=0,hi=hd[k].ne;
    while(hi-lo>1u){ const unsigned m=(lo+hi)/2u; if(hd[k].e[m].at<=b)lo=m; else hi=m; }
    const uint32_t o=b-hd[k].e[lo].at; if(n)*n=hd[k].e[lo].n-o;
    return hd[k].e[lo].lba+o;
}
uint32_t frf_hdf_lba(unsigned k,uint32_t b){ return hdf_find(k,b,0); }
void frf_hdf_boot(unsigned k,int boot){ if(k<HDFS && hd[k].on){ un[hd[k].unit].boot=(uint8_t)boot; umod=1; } }
void frf_hdf_write(unsigned k,int on){ if(k<HDFS && hd[k].on){ un[hd[k].unit].wp=(uint8_t)(!on || un[hd[k].parent].wp); umod=1; } }
int frf_hdf_end(unsigned k,int rdb,uint32_t type,int boot)
{
    unsigned i=FRF_UM_MAX_UNITS; const uint32_t cyl=hd[k].n/32u;
    while(i && un[i-1u].used)i--;
    if(!i || !un[hd[k].parent].used || !un[hd[k].parent].cap || cyl<4u)return 0;
    i--;
    if(!rdb){                                                  /* as every emulator takes it: 1 head, 32 sectors, 2 reserved */
        uint32_t *r=hd[k].head[0],*p=hd[k].head[1],sum;
        memset(hd[k].head,0,sizeof hd[k].head);
        r[0]=0x5244534bu; r[1]=64; r[3]=7; r[4]=512; r[5]=0x17; for(unsigned a=6;a<16u;a++)r[a]=0xffffffffu;
        r[7]=1; r[16]=cyl+2u; r[17]=32; r[18]=1; r[19]=1; r[20]=cyl+2u; r[24]=r[25]=cyl+2u; r[26]=3; r[33]=HDF_HEAD-1u; r[34]=2; r[35]=cyl+1u; r[36]=32; r[38]=1;
        p[0]=0x50415254u; p[1]=64; p[3]=7; p[4]=0xffffffffu; p[5]=1; p[9]=0x04484446u; p[10]=(uint32_t)('0'+k)<<24;       /* "HDF0" */
        if(part_name){
            uint8_t nm[32]; unsigned l=0; memset(nm,0,sizeof nm);
            while(part_name[l] && l<30u){ nm[l+1u]=(uint8_t)part_name[l]; l++; }
            nm[0]=(uint8_t)l; for(unsigned a=0;a<8u;a++)p[9u+a]=b32(nm+4u*a);
        }
        p[32]=16; p[33]=128; p[35]=1; p[36]=1; p[37]=32; p[38]=2; p[41]=2; p[42]=cyl+1u; p[43]=100; p[44]=1; p[45]=0x1fe00; p[46]=0x7ffffffeu; p[48]=type;
        for(unsigned a=0;a<2u;a++){ uint32_t *b=hd[k].head[a]; sum=0; for(unsigned j=0;j<64u;j++)sum+=b[j]; b[2]=0u-sum; }
    }
    const uint32_t change=un[i].change;
    memset(&un[i],0,sizeof un[i]);
    un[i].used=1; un[i].hdf=(uint8_t)(k+1u); un[i].addr=0xffu; un[i].wp=un[hd[k].parent].wp; un[i].rdb=1; un[i].boot=(uint8_t)boot; un[i].step=6u; un[i].change=change;
    hd[k].plain=!rdb; hd[k].unit=(uint8_t)i; hd[k].on=1;
    media(&un[i],rdb?hd[k].n:HDF_HEAD+cyl*32u);
    return 1;
}

/* a folder with a system in it. The boot volume is read from memory; where the folder is stands in one of its files */
int frf_folder_add(unsigned parent,const char *name)
{
    unsigned k=PART76,l=0; char t[32]="USB_"; uint8_t *at;
    for(;k<HDFS && hd[k].on;k++);
    if(k==HDFS || parent>=FRF_UM_MAX_UNITS)return 0;
    uint8_t *const m=folder[k-PART76];
    memcpy(m,folder_image,sizeof folder_image);
    at=m+FOLDER_MARK_AT; memset(at,'\n',79u);
    memcpy(at,"USB0:",5); at[3]=(uint8_t)('0'+parent); while(name[l] && l<60u){ at[5u+l]=(uint8_t)name[l]; l++; }
    const char *const nm=*name?name:"drive";
    for(l=0;nm[l] && l<26u;l++){ const char c=nm[l]; t[4u+l]=c==':'||c=='/'||c==' '?'_':c; }
    t[4u+l]=0;
    if(!frf_hdf_begin(k,parent) || !frf_hdf_add(k,0,sizeof folder_image/512u))return 0;
    part_name=t; const int ok=frf_hdf_end(k,0,0x444f5301u,0); part_name=0;
    if(!ok)return 0;
    un[hd[k].unit].wp=1; un[parent].fat=1; umod=1;
    kprintf("[USB-DISK] unit %u: AmigaOS can start from the folder \"%s\"\n",parent,name);
    return 1;
}

/* ---- start-up and media watch of a unit ---- */
static void rw10(uint8_t *c,uint8_t o,uint32_t l,uint32_t n)
{
    memset(c,0,10); c[0]=o; c[2]=(uint8_t)(l>>24); c[3]=(uint8_t)(l>>16); c[4]=(uint8_t)(l>>8); c[5]=(uint8_t)l; c[7]=(uint8_t)(n>>8); c[8]=(uint8_t)n;
}
enum { U_INQ,U_TUR,U_SENSE,U_CAP,U_WP,U_RDB,U_WATCH,U_WSENSE,U_START };
static void unit_op(unsigned i)
{
    const struct unit *u=&un[i]; uint8_t c[10]; memset(c,0,10); uwho=(uint8_t)i;
    switch(u->step){
    case U_INQ: c[0]=0x12; c[4]=36; op_go(u,c,6,36,1,5); break;
    case U_TUR: case U_WATCH: op_go(u,c,6,0,0,10); break;
    case U_SENSE: case U_WSENSE: c[0]=3; c[4]=18; op_go(u,c,6,18,1,5); break;
    case U_START: c[0]=0x1b; c[4]=1; op_go(u,c,6,0,0,20); break;
    case U_CAP: c[0]=0x25; op_go(u,c,10,8,1,10); break;
    case U_WP: c[0]=0x1a; c[2]=0x3f; c[4]=192; op_go(u,c,6,192,1,5); break;
    default: rw10(c,0x28,0,16); op_go(u,c,10,8192,1,10); break;            /* U_RDB */
    }
}
static void unit_result(struct unit *u,int r)
{
    const uint32_t t=tusb_time_millis_api(); u->next=t;
    if(r<0){ if(++u->errs>5u){ u->bad=1; media(u,0); } u->next=t+500u; if(u->step!=U_INQ)u->step=u->cap?U_WATCH:U_TUR; return; }
    switch(u->step){
    case U_INQ: u->rmb=r==1 && (buf[1]&0x80u); if(r==1 && (buf[0]&31u)!=0 && (buf[0]&31u)!=14u && (buf[0]&31u)!=7u)u->bad=1; u->step=U_TUR; break;
    case U_TUR: u->step=r==1?U_CAP:U_SENSE; break;
    case U_SENSE:
        if(r==1 && (buf[2]&15u)==2u && buf[12]==4u && buf[13]==2u)u->step=U_START;
        else{ u->step=U_TUR; if(u->tries<250u)u->tries++; u->next=t+(u->tries<20u?250u:2000u); }
        break;
    case U_START: u->step=U_TUR; u->next=t+250u; break;
    case U_CAP: {
        if(r!=1){ u->step=U_SENSE; break; }
        const uint32_t last=b32(buf),bs=b32(buf+4); if(bs!=FRF_UM_SECTOR_SIZE || !last){ u->bad=1; kprintf("[USB-DISK] unit %u: %u byte sectors not supported\n",(unsigned)(u-un),bs); break; }
        u->ncap=last==0xffffffffu?last:last+1u; u->tries=u->errs=u->rdb=u->wp=0; u->step=U_WP;
        break; }
    case U_WP: if(r==1 && op.got>=4u)u->wp=buf[2]>>7; u->step=U_RDB; break;
    case U_RDB: {
        uint32_t at[4]={0,0,0,0},len[4]={0,0,0,0}; uint8_t fat[4]={0,0,0,0}; unsigned fats=0;
        if(r==1)for(unsigned b=0;b<16u;b++)if(b32(buf+512u*b)==0x5244534bu)u->rdb=1;
        /* Partitions that get a unit of their own: Amiga ones (type 76), and FAT ones that AmigaOS would not find. fat95 takes the
         * first FAT partition of a drive, and none at all when it sees an Amiga partition table in front (seen with fat95 3.18). */
        if(r==1 && buf[510]==0x55u && buf[511]==0xaau)for(unsigned k=0;k<4u;k++){
            const uint8_t *e=buf+446u+16u*k;
            fat[k]=e[4]==0x0bu||e[4]==0x0cu||e[4]==0x06u||e[4]==0x0eu;
            if(fat[k]?!(u->rdb || fats++):e[4]!=0x76u||u->rdb)continue;
            at[k]=(uint32_t)e[8]|(uint32_t)e[9]<<8|(uint32_t)e[10]<<16|(uint32_t)e[11]<<24; len[k]=(uint32_t)e[12]|(uint32_t)e[13]<<8|(uint32_t)e[14]<<16|(uint32_t)e[15]<<24;
            if(!at[k] || at[k]>=u->ncap || len[k]>u->ncap-at[k])len[k]=0;
        }
        u->step=U_WATCH; u->next=t+1000u; media(u,u->ncap);
        for(unsigned k=0;k<4u;k++)if(len[k])for(unsigned h=FRF_FILES_HDFS;h<PART76;h++)if(!hd[h].on){
            if(frf_hdf_begin(h,(unsigned)(u-un)) && frf_hdf_add(h,at[k],len[k]) && frf_hdf_end(h,1,0,0) && fat[k]){
                struct unit *p=&un[hd[h].unit]; p->rdb=0; p->fat=1; umod=1;
                kprintf("[USB-DISK] unit %u: FAT partition %u of unit %u\n",(unsigned)(p-un),k+1u,(unsigned)(u-un));
            }
            break;
        }
        break; }
    case U_WATCH: u->next=t+1000u; if(r!=1){ u->step=U_WSENSE; u->next=t; } break;
    default: { const unsigned k=r==1?buf[2]&15u:0u;                         /* U_WSENSE */
        if(k==2u || k==6u){ media(u,0); u->tries=0; u->step=U_TUR; } else { u->step=U_WATCH; u->next=t+1000u; } break; }
    }
}

void frf_tinyusb_msc_mount(uint8_t addr)
{
    const unsigned luns=tuh_msc_get_maxlun(addr);
    drives++; newest=tusb_time_millis_api();
    for(unsigned l=0;l<luns;l++)for(unsigned i=0;i<FRF_UM_MAX_UNITS;i++)if(!un[i].used){
        const uint32_t change=un[i].change;                    /* keeps counting, so AmigaOS notices the swap */
        memset(&un[i],0,sizeof un[i]); un[i].used=1; un[i].addr=addr; un[i].lun=(uint8_t)l; un[i].change=change; un[i].next=tusb_time_millis_api(); break;
    }
    umod=1;
}
void frf_tinyusb_msc_unmount(uint8_t addr)
{
    volatile struct frf_um_shared *s=board();
    if(drives)drives--;
    if(op.on && op.addr==addr)op.on=0;
    for(unsigned i=0;i<FRF_UM_MAX_UNITS;i++)if(un[i].used && !un[i].hdf && un[i].addr==addr)hdfs_gone(i);
    for(unsigned i=0;i<FRF_UM_MAX_UNITS;i++)if(un[i].used && un[i].addr==addr){
        if(un[i].cap){ un[i].change++; media_count++; }
        if(hf.on && hf.on<3u && hf.unit==i)hf.on=4;
        un[i].used=0; un[i].cap=0;
        if(fr_on && fr_u==i)fr_done(s,0);
        if(sync_unit==i)sync_unit=NONE;
    }
    umod=1;
}

/* called once per round of the CPU1 loop */
void frf_tinyusb_msc_service(void)
{
    volatile struct frf_um_shared *s=board();
    if(!begun)begun=newest=tusb_time_millis_api()|1u;
    if(s)units_publish(s);
    if(op.on){
        const int r=op_poll(); if(!r)return;
        op.on=0; last_io=tusb_time_millis_api();
        if(fr_on==2){
            struct unit *u=&un[fr_p];
            if(r==1 && op.got==op.len){
                if(fr_wr){ sync_unit=(uint8_t)fr_p; sync_at=last_io+700u; }
                else if(s)for(uint32_t i=0;i<op.len;i+=4u)*(volatile uint32_t*)(s->data+fr_pos*FRF_UM_SECTOR_SIZE+i)=*(const uint32_t*)(const void*)(buf+i);
                u->errs=0; fr_pos+=fr_cnt; fr_try=0;
                if(fr_pos<fr_n)fr_on=1; else fr_done(s,1);
            }else if(!fr_wr && fr_try++<2u)fr_on=1;               /* reads may be repeated, writes never */
            else{ fr_done(s,0); u->step=U_WATCH; u->next=last_io; }
        }else if(hf.on==2u){
            if(r==1 && op.got==op.len)hf.on=3;
            else if(hf.tries++<2u)hf.on=1;
            else{ hf.on=4; un[hf.unit].step=U_WATCH; un[hf.unit].next=last_io; }
        }else if(uwho<FRF_UM_MAX_UNITS && un[uwho].used)unit_result(&un[uwho],r);
        return;
    }
    if(hf.on>=3u)return;                                       /* buf holds what the menu has not taken yet */
    if(s && !fr_on && __atomic_load_n(&s->state,__ATOMIC_ACQUIRE)==FRF_UM_REQ){
        const uint32_t cmd=s->command; fr_seq=s->sequence; fr_lba=s->lba; fr_n=s->sectors; fr_u=ext(s)->request_unit; fr_wr=cmd==FRF_UM_WRITE; fr_try=0; fr_pos=0;
        __atomic_store_n(&s->state,FRF_UM_BUSY,__ATOMIC_RELEASE);
        const struct unit *u=fr_u<FRF_UM_MAX_UNITS?&un[fr_u]:0;
        if(!u || !u->used || !u->cap || (cmd!=FRF_UM_READ && cmd!=FRF_UM_WRITE) || !fr_n || fr_n>FRF_UM_MAX_SECTORS || fr_lba>=u->cap || fr_n>u->cap-fr_lba || (fr_wr && u->wp))fr_done(s,0);
#ifndef FRF_TINYUSB_MSC_WRITE
        else if(fr_wr)fr_done(s,0);
#endif
        else fr_on=1;
    }
    if(fr_on==1 && s){
        uint8_t c[10]; uint32_t lba=fr_lba+fr_pos; volatile uint8_t *d=s->data+fr_pos*FRF_UM_SECTOR_SIZE;
        fr_cnt=fr_n-fr_pos; fr_p=fr_u;
        if(un[fr_u].hdf){                                      /* a file can lie in pieces */
            const unsigned k=un[fr_u].hdf-1u; uint32_t n;
            if(hd[k].plain && lba<HDF_HEAD){
                if(fr_wr){ fr_done(s,0); return; }
                for(uint32_t i=0;i<128u;i++)((volatile uint32_t*)d)[i]=lba<2u?hd[k].head[lba][i]:0u;
                if(++fr_pos==fr_n)fr_done(s,1);
                return;
            }
            if(k>=PART76){                                     /* a boot volume in memory */
                memcpy(buf,folder[k-PART76]+(lba-HDF_HEAD)*512u,512u);
                for(uint32_t i=0;i<128u;i++)((volatile uint32_t*)d)[i]=((const uint32_t*)(const void*)buf)[i];
                if(++fr_pos==fr_n)fr_done(s,1);
                return;
            }
            lba=hdf_find(k,lba-(hd[k].plain?HDF_HEAD:0u),&n); if(fr_cnt>n)fr_cnt=n;
            fr_p=hd[k].parent;
        }
        rw10(c,fr_wr?0x2a:0x28,lba,fr_cnt);
        if(fr_wr)for(uint32_t i=0;i<fr_cnt*FRF_UM_SECTOR_SIZE;i+=4u)*(uint32_t*)(void*)(buf+i)=*(volatile uint32_t*)(d+i);
        fr_on=2; op_go(&un[fr_p],c,10,fr_cnt*FRF_UM_SECTOR_SIZE,!fr_wr,fr_wr?30u:15u); return;
    }
    if(hf.on==1u){
        if(!frf_msc_unit_sectors(hf.unit)){ hf.on=4; return; }
        uint8_t c[10]; rw10(c,0x28,hf.lba,hf.n);
        hf.on=2; op_go(&un[hf.unit],c,10,hf.n*FRF_UM_SECTOR_SIZE,1,15u); return;
    }
    if(sync_unit!=NONE && due(sync_at)){                       /* written data must reach the medium, not only the drive's cache */
        const unsigned i=sync_unit; uint8_t c[10]; memset(c,0,10); c[0]=0x35; sync_unit=NONE; uwho=NONE;
        if(un[i].used && un[i].cap){ op_go(&un[i],c,10,0,0,30); return; }
    }
    for(unsigned k=0;k<FRF_UM_MAX_UNITS;k++){
        static unsigned rr; const unsigned i=rr++%FRF_UM_MAX_UNITS; const struct unit *u=&un[i];
        if(!u->used || u->hdf || u->bad || !due(u->next) || (u->cap && (!u->rmb || !due(last_io+1000u))))continue;
        unit_op(i); return;
    }
}

/* the ROM's USB stack takes the drives over: we have none any more */
void frf_msc_release(void)
{
    memset(un,0,sizeof un); for(unsigned k=0;k<HDFS;k++)hd[k].on=0; drives=0; op.on=0; fr_on=0; sync_unit=NONE; uwho=NONE; umod=1; media_count++;
    if(hf.on)hf.on=4;
}
