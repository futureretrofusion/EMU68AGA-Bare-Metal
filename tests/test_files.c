/* The menu's USB file list (frf_files.c) on disk images.
 * gcc -O1 -g -fsanitize=address,undefined -I machine/Emu68/src/frf_usb/tinyusb tests/test_files.c -o t
 * t image...            lists everything, loads every ADF, prints name and a checksum
 * t -f image            the same with every n-th read failing and random damage: must end, never crash */
#include <stdio.h>
#include <stdlib.h>
#include "../machine/Emu68/src/frf_usb/tinyusb/frf_files.c"
static FILE *img; static uint32_t secs, reads, failat, noise; static uint8_t sec[8192]; static int wait_, on;
static uint32_t rn(void){ static uint32_t s=12345; s^=s<<13; s^=s>>17; s^=s<<5; return s; }
uint32_t frf_msc_unit_sectors(unsigned u){ return u==2?secs:0; }
uint32_t frf_msc_media(void){ return 1; }
int frf_msc_host_read(unsigned u,uint32_t l,uint32_t n)
{
    if(on||u!=2||!n||n>16||l>=secs||n>secs-l){ if(!on){ on=2; wait_=0; } return on==2; }
    if(rn()%4==0)return 0;
    reads++; fseek(img,(long)l*512,SEEK_SET); if(fread(sec,512,n,img)!=n)abort();
    if(noise&&rn()%noise==0)for(int i=0;i<4;i++)sec[rn()%(n*512)]=(uint8_t)rn();
    on=failat&&rn()%failat==0?2:1; wait_=rn()%3; return 1;
}
int frf_msc_host_poll(const uint8_t **d){ if(wait_-->0)return 0; int r=on==1?1:-1; on=0; *d=sec; return r; }
static uint8_t *image;
static int ask(int q,uint32_t i){ if(!frf_files_ask(q,i,image))return -1; long g=0; while(frf_files.busy){ frf_files_service(); if(++g>20000000){ puts("HANGS"); exit(2);} } return frf_files.error; }
static void walk(int quiet,int lv)
{
    static struct frf_file save[8][FRF_FILES_MAX]; int n=frf_files.n;
    if(!quiet)printf("%*s[%s] %d entries, %d of another size\n",lv*2,"",frf_files.path,n,frf_files.other);
    memcpy(save[lv],frf_files.f,sizeof save[0]);
    for(int i=0;i<n;i++){
        struct frf_file *e=&save[lv][i];
        if(e->kind==FK_ADF){
            int r=ask(FQ_LOAD,(uint32_t)i); uint32_t s=0; for(uint32_t k=0;k<e->size;k++)s=s*31+image[k];
            if(!quiet)printf("%*s%s  %u  %s %08x\n",lv*2+2,"",e->name,e->size,r?frf_files_error_text(r):"ok",r?0:s);
        }else{
            if(!quiet)printf("%*s%s/\n",lv*2+2,"",e->name);
            if(lv>=7||quiet&&rn()%3)continue;
            int d=frf_files.depth,r=ask(FQ_ENTER,(uint32_t)i);
            if(r){ if(!quiet)printf("   %s\n",frf_files_error_text(r)); if(r!=FE_DEEP)return; continue; }
            walk(quiet,lv+1);
            while(frf_files.depth>d)if(ask(FQ_UP,0))return;
            if(e->kind==FK_VOLUME&&ask(FQ_UP,0))return;
            if(!quiet&&(frf_files.n!=n||memcmp(save[lv],frf_files.f,sizeof(struct frf_file)*n)))puts("   LIST DIFFERS AFTER GOING UP");
        }
    }
}
int main(int c,char**v)
{
    int f=c>1&&!strcmp(v[1],"-f"); image=malloc(1802240);
    for(int a=1+f;a<c;a++){
        img=fopen(v[a],"rb"); if(!img)return 1; fseek(img,0,SEEK_END); secs=(uint32_t)(ftell(img)/512);
        if(!f){ printf("== %s\n",v[a]); int r=ask(FQ_SCAN,0); if(r)puts(frf_files_error_text(r)); else { walk(0,0); while(frf_files.depth)ask(FQ_UP,0); if(frf_files.volumes==1){ puts(" root:"); walk(0,0);} } }
        else { for(int k=0;k<1500;k++){ failat=k%3==0?20+rn()%50:0; noise=k%3?1+rn()%12:0; if(!ask(FQ_SCAN,0))walk(1,0); } printf("%s survived, %u reads\n",v[a],reads); }
        fclose(img); on=0;
    }
}
