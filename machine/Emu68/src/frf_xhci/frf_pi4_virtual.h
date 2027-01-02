/* SPDX-License-Identifier: GPL-2.0-or-later
 * Drives of the Pi 4 that are not drives: .hdf files on a FAT drive, Amiga partitions (type 76) of a card made for Emu68 or
 * PiStorm, and boot volumes for folders with a system in them. The same thing as frf_usb/tinyusb/frf_tinyusb_msc_bridge.c
 * has for the Pi 3. They are the last units, the real drives the first ones. Included by frf_pi4_usb_mass_multi.c. */
#include "frf_files.h"
#include "frf_folder_image.h"
#define V_FOLDERS 3u
#define V_PART76  (FRF_FILES_HDFS+4u)
#define V_ALL     (V_PART76+V_FOLDERS)
#define V_EXT     4096u
#define V_HEAD    64u                       /* blocks made up in front of a file without a partition table */
static uint8_t v_folder[V_FOLDERS][65536] __attribute__((aligned(4)));
static const char *v_name;
static struct { uint8_t on,unit,parent,plain; uint32_t n,cap,flags; unsigned ne; struct { uint32_t at,lba,n; } e[V_EXT]; uint32_t head[2][128]; } vd[V_ALL];
static uint32_t v_change[UMAX], v_begun_ms;

static uint32_t ms_now(void){ return (uint32_t)(um_now()*1000u/um_hz()); }
static int v_at(uint32_t unit){ for(unsigned k=0;k<V_ALL;k++)if(vd[k].on && vd[k].unit==unit)return (int)k; return -1; }
static uint32_t v_lowest(void){ uint32_t l=UMAX; for(unsigned k=0;k<V_ALL;k++)if(vd[k].on && vd[k].unit<l)l=vd[k].unit; return l; }
void frf_hdf_drop(unsigned k)
{
    if(k>=V_ALL || !vd[k].on)return;
    vd[k].on=0; v_change[vd[k].unit]++;
}
static void v_gone(uint32_t parent){ for(unsigned k=0;k<V_ALL;k++)if(vd[k].on && vd[k].parent==parent)frf_hdf_drop(k); }
int frf_hdf_begin(unsigned k,unsigned parent)
{
    if(k>=V_ALL || parent>=used_units)return 0;
    frf_hdf_drop(k);
    vd[k].parent=(uint8_t)parent; vd[k].ne=0; vd[k].n=0;
    return 1;
}
int frf_hdf_add(unsigned k,uint32_t lba,uint32_t n)
{
    if(vd[k].ne && vd[k].e[vd[k].ne-1u].lba+vd[k].e[vd[k].ne-1u].n==lba)vd[k].e[vd[k].ne-1u].n+=n;
    else{
        if(vd[k].ne==V_EXT)return 0;
        vd[k].e[vd[k].ne].at=vd[k].n; vd[k].e[vd[k].ne].lba=lba; vd[k].e[vd[k].ne++].n=n;
    }
    vd[k].n+=n; return 1;
}
static uint32_t v_find(unsigned k,uint32_t b,uint32_t *n)
{
    unsigned lo=0,hi=vd[k].ne;
    while(hi-lo>1u){ const unsigned m=(lo+hi)/2u; if(vd[k].e[m].at<=b)lo=m; else hi=m; }
    const uint32_t o=b-vd[k].e[lo].at; if(n)*n=vd[k].e[lo].n-o;
    return vd[k].e[lo].lba+o;
}
uint32_t frf_hdf_lba(unsigned k,uint32_t b){ return v_find(k,b,0); }
void frf_hdf_boot(unsigned k,int boot){ if(k<V_ALL && vd[k].on)vd[k].flags=(vd[k].flags&~FRF_UM_UNIT_BOOT)|(boot?FRF_UM_UNIT_BOOT:0u); }
void frf_hdf_write(unsigned k,int on)
{
    if(k<V_ALL && vd[k].on)vd[k].flags=(vd[k].flags&~FRF_UM_UNIT_WRITE)|(on && vd[k].parent<used_units?units[vd[k].parent].flags&FRF_UM_UNIT_WRITE:0u);
}
int frf_hdf_end(unsigned k,int rdb,uint32_t type,int boot)
{
    const uint32_t cyl=vd[k].n/32u; uint32_t i=UMAX;
    while(i>used_units && v_at(i-1u)>=0)i--;                    /* the last one nobody has */
    if(i<=used_units || vd[k].parent>=used_units || !units[vd[k].parent].cap || cyl<4u)return 0;
    i--;
    if(!rdb){                                                   /* as every emulator takes it: 1 head, 32 sectors, 2 reserved */
        uint32_t *r=vd[k].head[0],*p=vd[k].head[1],sum;
        zero((uint8_t*)vd[k].head,sizeof vd[k].head);
        r[0]=0x5244534bu; r[1]=64; r[3]=7; r[4]=512; r[5]=0x17; for(unsigned a=6;a<16u;a++)r[a]=0xffffffffu;
        r[7]=1; r[16]=cyl+2u; r[17]=32; r[18]=1; r[19]=1; r[20]=cyl+2u; r[24]=r[25]=cyl+2u; r[26]=3; r[33]=V_HEAD-1u; r[34]=2; r[35]=cyl+1u; r[36]=32; r[38]=1;
        p[0]=0x50415254u; p[1]=64; p[3]=7; p[4]=0xffffffffu; p[5]=1; p[9]=0x04484446u; p[10]=(uint32_t)('0'+k)<<24;       /* "HDF0" */
        if(v_name){
            uint8_t nm[32]; unsigned l=0; zero(nm,sizeof nm);
            while(v_name[l] && l<30u){ nm[l+1u]=(uint8_t)v_name[l]; l++; }
            nm[0]=(uint8_t)l; for(unsigned a=0;a<8u;a++)p[9u+a]=be32(nm+4u*a);
        }
        p[32]=16; p[33]=128; p[35]=1; p[36]=1; p[37]=32; p[38]=2; p[41]=2; p[42]=cyl+1u; p[43]=100; p[44]=1; p[45]=0x1fe00; p[46]=0x7ffffffeu; p[48]=type;
        for(unsigned a=0;a<2u;a++){ uint32_t *b=vd[k].head[a]; sum=0; for(unsigned j=0;j<64u;j++)sum+=b[j]; b[2]=0u-sum; }
    }
    vd[k].plain=!rdb; vd[k].unit=(uint8_t)i;
    vd[k].cap=rdb?vd[k].n:V_HEAD+cyl*32u;
    vd[k].flags=FRF_UM_UNIT_RDB|FRF_UM_UNIT_HDF|(boot?FRF_UM_UNIT_BOOT:0u)|(k<V_PART76?units[vd[k].parent].flags&FRF_UM_UNIT_WRITE:0u);
    vd[k].on=1; v_change[i]++;
    kprintf("[USB-DISK] unit %u: %u sectors of unit %u\n",i,vd[k].cap,vd[k].parent);
    return 1;
}
/* a folder with a system in it. The boot volume is read from memory; where the folder is stands in one of its files */
int frf_folder_add(unsigned parent,const char *name)
{
    unsigned k=V_PART76,l=0; char t[32]="USB_"; uint8_t *at;
    for(;k<V_ALL && vd[k].on;k++);
    if(k==V_ALL || parent>=used_units || parent>7u)return 0;
    uint8_t *const m=v_folder[k-V_PART76];
    for(unsigned i=0;i<sizeof folder_image;i++)m[i]=folder_image[i];
    at=m+FOLDER_MARK_AT; for(unsigned i=0;i<79u;i++)at[i]='\n';
    at[0]='U'; at[1]='S'; at[2]='B'; at[3]=(uint8_t)('0'+parent); at[4]=':';
    while(name[l] && l<60u){ at[5u+l]=(uint8_t)name[l]; l++; }
    const char *const nm=*name?name:"drive";
    for(l=0;nm[l] && l<26u;l++){ const char c=nm[l]; t[4u+l]=c==':'||c=='/'||c==' '?'_':c; }
    t[4u+l]=0;
    if(!frf_hdf_begin(k,parent) || !frf_hdf_add(k,0,sizeof folder_image/512u))return 0;
    v_name=t; const int ok=frf_hdf_end(k,0,0x444f5301u,0); v_name=0;
    if(!ok)return 0;
    units[parent].flags|=FRF_UM_UNIT_FAT; ++units[parent].change;
    return 1;
}
/* the partitions of type 76, and FAT ones, from the first sectors of a drive (in payload); written to only when an Amiga partition table is in it */
static void v_part76(uint32_t i)
{
    uint32_t at[4]={0,0,0,0},len[4]={0,0,0,0}; uint8_t fat[4]={0,0,0,0}; unsigned fats=0;
    const unsigned rdb=units[i].flags&FRF_UM_UNIT_RDB;
    if(payload[510]!=0x55u || payload[511]!=0xaau)return;
    for(unsigned k=0;k<4u;k++){
        const uint8_t *e=payload+446u+16u*k;
        /* FAT ones too, where AmigaOS would not find them: fat95 takes a drive's first, and none behind an Amiga partition table */
        fat[k]=e[4]==0x0bu||e[4]==0x0cu||e[4]==0x06u||e[4]==0x0eu;
        if(fat[k]?!(rdb || fats++):e[4]!=0x76u||rdb)continue;
        at[k]=le32(e+8); len[k]=le32(e+12);
        if(!at[k] || at[k]>=units[i].cap || len[k]>units[i].cap-at[k])len[k]=0;
    }
    for(unsigned k=0;k<4u;k++)if(len[k])for(unsigned h=FRF_FILES_HDFS;h<V_PART76;h++)if(!vd[h].on){
        uint8_t cdb[10]; uint32_t rdsk=0;
        if(frf_hdf_begin(h,i) && frf_hdf_add(h,at[k],len[k]) && frf_hdf_end(h,1,0,0) && len[k]>=16u){
            if(fat[k]){ vd[h].flags=(vd[h].flags&~FRF_UM_UNIT_RDB)|FRF_UM_UNIT_FAT|(units[i].flags&FRF_UM_UNIT_WRITE); break; }
            disk_cdb(cdb,0x28u,at[k],16u);
            if(bot(i,cdb,10u,payload,8192u,1))for(unsigned b=0;b<16u;b++)if(be32(payload+512u*b)==0x5244534bu)rdsk=1;
            if(rdsk)vd[h].flags|=FRF_UM_UNIT_WRITE;
        }
        break;
    }
}
int frf_msc_settled(void)                                       /* every drive has said what it is, or has had its time to */
{
    if(!v_begun_ms || ms_now()-v_begun_ms<1500u)return 0;
    for(uint32_t i=0;i<used_units;i++)
        if(!units[i].dead && (units[i].cap?!units[i].scan_done:units[i].attempts<2u))return 0;
    return 1;
}
unsigned frf_msc_mounted(void)
{
    volatile struct frf_um_shared *s=__atomic_load_n(&frf_um_host,__ATOMIC_ACQUIRE);
    return s && s->magic==FRF_UM_MAGIC?((volatile struct frf_um_boot*)((uintptr_t)s+FRF_UM_BOOT_OFFSET))->mounted:0u;
}
static void v_tell(volatile struct frf_um_shared *s)            /* what the driver in the ROM waits for before it mounts */
{
    extern volatile int frf_usb_now;
    volatile struct frf_um_boot *b=(volatile struct frf_um_boot*)((uintptr_t)s+FRF_UM_BOOT_OFFSET);
    const uint32_t t=ms_now();
    if(!v_begun_ms)v_begun_ms=t|1u;
    b->ms=t;
    if(!b->ready && (frf_usb_now || (frf_msc_settled() && frf_files.autodone) || t-v_begun_ms>15000u))b->ready=1;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    b->magic=FRF_UM_BOOT_MAGIC;
}
/* a request for one of these units: 1 good. Pieces go to the drive one after the other */
static int v_request(unsigned k,uint32_t lba,uint32_t n,int wr,volatile uint8_t *data)
{
    if(lba>=vd[k].cap || n>vd[k].cap-lba || (wr && !(vd[k].flags&FRF_UM_UNIT_WRITE)))return 0;
    while(n){
        uint32_t c=1u;
        if(vd[k].plain && lba<V_HEAD){
            if(wr)return 0;
            const uint8_t *h=(const uint8_t*)vd[k].head[lba&1u];
            for(uint32_t i=0;i<512u;i++)data[i]=lba<2u?h[i]:0u;
        }else if(k>=V_PART76){
            const uint8_t *f=v_folder[k-V_PART76]+(lba-V_HEAD)*512u;
            for(uint32_t i=0;i<512u;i++)data[i]=f[i];
        }else{
            const uint32_t p=vd[k].parent; uint8_t cdb[10];
            const uint32_t at=v_find(k,lba-(vd[k].plain?V_HEAD:0u),&c); if(c>n)c=n;
            const uint32_t bytes=c*512u;
            if(p>=used_units || !units[p].cap || units[p].dead || at>=units[p].cap || c>units[p].cap-at)return 0;
            disk_cdb(cdb,wr?0x2au:0x28u,at,c);
            if(wr){
                for(uint32_t i=0;i<bytes;i++)payload[i]=data[i];
                if(!bot(p,cdb,10u,payload,bytes,0)){ kill_host(units[p].host); return 0; }
                um_wrote(p);
            }else{
                if(!bot(p,cdb,10u,payload,bytes,1))return 0;
                for(uint32_t i=0;i<bytes;i++)data[i]=payload[i];
            }
        }
        lba+=c; n-=c; data+=c*512u;
    }
    return 1;
}
