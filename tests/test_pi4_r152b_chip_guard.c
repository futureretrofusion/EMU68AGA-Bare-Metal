/* Host integration: actual chipset serializer plus four independent state
 * images, synthetic CPU/CIA and guest RAM. Not a hardware runtime test. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"
#include "../machine/arm/frf_snap_slot.h"
#include "../machine/arm/frf_snap_vcia.h"
struct cpu_sample { uint32_t d[8],a[8],pc,sr; };
static uint8_t chip[2u<<20],fast[0x2008];
#define GAME_CHIP 0x1c0000u
static struct cpu_sample cpu;
static struct frf_vcia_snapshot cia;
static struct frf_snap_range game={0x1000ff8,sizeof fast};
static uint8_t *save(aga_t *a,unsigned k){
 struct frf_slot_header h={0};
 h.version=FRF_SLOT_VERSION;h.session=9;h.pc=cpu.pc;h.slave=0x1001000;
 h.ctx_bytes=sizeof cpu;h.cia_bytes=sizeof cia;h.aga_bytes=aga_state_size();
 h.chip_bytes=GAME_CHIP;h.nranges=1;h.ranges[0]=game;
 assert(frf_slot_layout(&h,FRF_SLOT_BYTES));
 uint8_t *dst=calloc(1,h.bytes);assert(dst);
 uint8_t *p=dst+FRF_SLOT_HDR_BYTES;
 memcpy(p,&cpu,sizeof cpu);p+=sizeof cpu;memcpy(p,&cia,sizeof cia);p+=sizeof cia;
 assert(aga_state_save(a,p,h.aga_bytes));p+=h.aga_bytes;
 memcpy(p,chip,h.chip_bytes);p+=h.chip_bytes;memcpy(p,fast,sizeof fast);
 h.checksum=frf_slot_hash(dst+FRF_SLOT_HDR_BYTES,h.bytes-FRF_SLOT_HDR_BYTES);
 h.header_checksum=frf_slot_header_hash(&h);h.magic=FRF_SLOT_MAGIC;memcpy(dst,&h,sizeof h);
 assert(k<4);return dst;
}
static int load(aga_t *a,uint8_t *src,size_t size){
 struct frf_slot_header h;memcpy(&h,src,sizeof h);
 uint8_t *p=src+FRF_SLOT_HDR_BYTES;
 if(!frf_slot_validate(&h,size,9,0x1001000,0,&game,1,sizeof cpu,sizeof cia,aga_state_size(),GAME_CHIP,p))return 0;
 struct cpu_sample c;struct frf_vcia_snapshot v;
 memcpy(&c,p,sizeof c);p+=sizeof c;memcpy(&v,p,sizeof v);p+=sizeof v;
 if(c.pc!=h.pc||!frf_vcia_snapshot_valid(&v,54000000)||!aga_state_live_compatible(a,p,h.aga_bytes))return 0;
 assert(aga_state_load(a,p,h.aga_bytes));aga_audio_snapshot_resync(a);p+=h.aga_bytes;
 memcpy(chip,p,h.chip_bytes);p+=h.chip_bytes;memcpy(fast,p,sizeof fast);
 cpu=c;cia=v;return 1;
}
int main(void){
 assert(frf_snap_chip_span_valid(GAME_CHIP,sizeof chip));
 assert(frf_snap_chip_span_valid(sizeof chip,sizeof chip));
 assert(!frf_snap_chip_span_valid(0,sizeof chip));
 assert(!frf_snap_chip_span_valid(GAME_CHIP+1,sizeof chip));
 assert(!frf_snap_chip_span_valid(sizeof chip+2,sizeof chip));
 aga_config_t cfg={0};cfg.blit_immediate=1;cfg.render=1;
 aga_t *a=aga_create(chip,sizeof chip,&cfg);assert(a);
 uint8_t *slots[4];uint32_t beams[4],colors[4];size_t sizes[4];
 for(unsigned k=0;k<4;k++){
  memset(chip,k+1,sizeof chip);memset(fast,0x80+k,sizeof fast);
  cpu.pc=0x1001000+2*k;cpu.d[0]=0x12340000+k;cia.freq=54000000;cia.cia[0].ta=100+k;
  aga_custom_wput(a,COLOR00,0x123+k);aga_run_cycles(a,7000+900*k);
  beams[k]=aga_beam_word(a);colors[k]=a->color[0];slots[k]=save(a,k);
  struct frf_slot_header h;memcpy(&h,slots[k],sizeof h);sizes[k]=h.bytes;
 }
 for(int rep=0;rep<16;rep++)for(int k=3;k>=0;k--){
  memset(chip,0,GAME_CHIP);memset(chip+GAME_CHIP,0xA0+rep,sizeof chip-GAME_CHIP);
  memset(fast,0,sizeof fast);cpu.d[0]=0;cia.cia[0].ta=0;
  assert(load(a,slots[k],sizes[k]));
  assert(cpu.d[0]==0x12340000u+(unsigned)k&&cia.cia[0].ta==100+k);
  assert(chip[0]==k+1&&chip[GAME_CHIP-1]==k+1&&fast[0]==0x80+k&&fast[sizeof fast-1]==0x80+k);
  assert(aga_beam_word(a)==beams[k]&&a->color[0]==colors[k]);
  for(size_t j=GAME_CHIP;j<sizeof chip;j++)assert(chip[j]==0xA0+rep);
 }
 /* Rejected live mode must leave CPU, RAM and chipset unchanged. */
 a->weave_now=1;assert(!load(a,slots[0],sizes[0]));a->weave_now=0;
 a->blt.busy=1;a->blt.irq_cck=1;assert(!load(a,slots[0],sizes[0]));a->blt.busy=0;a->blt.irq_cck=0;
 assert(aga_state_live_ready(a));
 slots[1][sizes[1]-1]^=1;uint32_t b=aga_beam_word(a);uint8_t x=chip[0];
 assert(!load(a,slots[1],sizes[1]));assert(aga_beam_word(a)==b&&chip[0]==x);
 for(int k=0;k<4;k++)free(slots[k]);aga_destroy(a);
 puts("PASS R152B: 64 four-slot host restores; 256 KiB AmigaOS Chip RAM tail unchanged byte-for-byte each time; invalid BaseMem and incompatible/corrupt state rejected");
}
