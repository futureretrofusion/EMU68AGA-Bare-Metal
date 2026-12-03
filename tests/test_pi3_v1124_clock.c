#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "internal.h"
#include "../machine/core/src/audio.c"
int main(void){
 uint8_t *chip=calloc(1,2u<<20); assert(chip);
 aga_config_t cfg={0}; aga_t *a=aga_create(chip,2u<<20,&cfg);assert(a);
 for(int strap=0;strap<2;strap++){
  aga_set_ntsc(a,strap);aga_reset(a);
  assert(aga_is_ntsc_clock(a)==strap);
  assert(aga_is_ntsc(a)==strap);
  aud_clock(a);int32_t sample=cck_per_sample;
  assert(sample==(int32_t)((strap?3579545.0:3546895.0)*65536.0/a->audio_rate));
  for(int i=0;i<100;i++){
   aga_custom_wput(a,BEAMCON0,0x20);aga_run_frame(a);assert(!aga_is_ntsc(a));
   assert(aga_is_ntsc_clock(a)==strap && cck_per_sample==sample);
   aga_custom_wput(a,BEAMCON0,0);aga_run_frame(a);assert(aga_is_ntsc(a));
   assert(aga_is_ntsc_clock(a)==strap && cck_per_sample==sample);
  }
 }
 aga_destroy(a);free(chip);
 puts("PASS 1.124: 400 PAL/NTSC geometry changes preserve selected crystal and actual audio sample divisor");
}
