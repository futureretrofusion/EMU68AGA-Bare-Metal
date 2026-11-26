/* Host execution of actual portable core, no fake beam implementation. */
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include "internal.h"
static unsigned line(uint32_t v){return ((v>>16)&7)*256+((v>>8)&255);}
static unsigned hp(uint32_t v){return v&255;}
int main(void){
 uint8_t *chip=calloc(1,2*1024*1024);
 aga_config_t cfg={0}; cfg.blit_immediate=1;
 aga_t *a=aga_create(chip,2*1024*1024,&cfg); assert(a);
 unsigned n=0;
 for(unsigned i=0;i<313*227*2;i++){
   uint32_t bw=aga_beam_word(a), actual=aga_peek_beam(a,VPOSR,4);
   assert(line(actual)==(unsigned)aga_get_vpos(a)); assert(hp(actual)==(unsigned)aga_get_hpos(a));
   uint32_t lead=aga_beam_value(a,bw,VPOSR,4,8,1);
   assert(line(lead)==line(actual));assert(hp(lead)>=hp(actual)&&hp(lead)<=226);
   assert(aga_peek_beam(a,VPOSR+1,1)==((actual>>16)&255));
   assert(aga_peek_beam(a,VHPOSR,2)==(actual&65535));
   aga_run_cycles(a,1);n++;
 }
 assert(aga_frame_count(a)==2);
 aga_custom_wput(a,VPOSW,0x8000); aga_custom_wput(a,VHPOSW,0xff00);
 aga_run_cycles(a,226);
 uint32_t bw=aga_beam_word(a);
 assert(line(aga_beam_value(a,bw,VPOSR,4,8,1))==255);
 assert(line(aga_beam_value(a,bw,VPOSR,4,1,0))==256);
 aga_run_cycles(a,1); assert(line(aga_peek_beam(a,VPOSR,4))==256);
 assert(line(aga_beam_value(a,bw,VPOSR,4,8,1))==255);
 aga_reset(a);assert(line(aga_peek_beam(a,VPOSR,4))==0);
 aga_custom_wput(a,BEAMCON0,0);aga_run_frame(a);
 assert(aga_lines_per_frame(a)==AGA_NTSC_VPOS+1);
 unsigned longlines=0,shortlines=0;
 for(unsigned i=0;i<600;i++){
   unsigned len=aga_cycles_per_line(a);
   uint32_t snap=aga_beam_word(a);
   assert(len==227||len==228);
   if(len==228)longlines++;else shortlines++;
   assert(hp(aga_beam_value(a,snap,VPOSR,4,len+2,1))==len-1);
   aga_run_line(a);
 }
 assert(longlines>290&&shortlines>290);
 aga_custom_wput(a,BEAMCON0,BEAMCON0_LOLDIS);
 aga_run_line(a);assert(aga_cycles_per_line(a)==227);
 aga_custom_wput(a,BEAMCON0,BEAMCON0_DISPLAYPAL);aga_run_frame(a);
 assert(aga_lines_per_frame(a)==313);
 uint16_t regs[256]={0};regs[BEAMCON0>>1]=BEAMCON0_DISPLAYPAL;
 aga_run_cycles(a,1000);aga_load_registers(a,regs);
 assert(line(aga_peek_beam(a,VPOSR,4))==0&&hp(aga_peek_beam(a,VPOSR,4))==0);
 aga_destroy(a);free(chip);
 printf("PASS R148: %u CCKs; PAL rollover, V8 line 255/256, old snapshot stability, byte/word/long reads, reset, NTSC LOL and LOLDIS, PAL return and register reload\n",n);
 return 0;
}
