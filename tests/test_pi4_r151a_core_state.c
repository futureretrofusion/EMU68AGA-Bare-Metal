#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "internal.h"
static int irq_count,last_ipl;
static void irq(void *u,int ipl){assert(u==(void*)0x1234);irq_count++;last_ipl=ipl;}
int main(void){
 uint8_t *chip=calloc(1,2u<<20),*chip2=calloc(1,1u<<20);
 aga_config_t cfg={0};cfg.blit_immediate=1;
 aga_t *a=aga_create(chip,2u<<20,&cfg),*b=aga_create(chip2,1u<<20,&cfg);assert(a&&b);
 aga_hooks_t h={0};h.ipl_changed=irq;h.user=(void*)0x1234;aga_set_hooks(a,&h);
 uint32_t *pages=calloc(3u*AGA_OUT_W*AGA_OUT_H,4);assert(pages);
 aga_set_framebuffers3(a,pages,pages+AGA_OUT_W*AGA_OUT_H,pages+2*AGA_OUT_W*AGA_OUT_H);
 aga_custom_wput(a,INTENA,0xc020);aga_custom_wput(a,INTREQ,0x8020);
 aga_custom_wput(a,COLOR00,0x0abc);aga_run_cycles(a,12345);
 uint32_t beam=aga_beam_word(a),color=a->color[0];int frame=a->frame;
 size_t n=aga_state_size();uint8_t *state=malloc(n),*state2=malloc(n);assert(state&&state2);
 assert(!aga_state_save(a,state,n-1));assert(aga_state_save(a,state,n));
 assert(aga_state_validate(a,state,n));assert(!aga_state_validate(b,state,n));
 assert(!aga_state_load(a,state,n-1));
 aga_run_cycles(a,34567);aga_custom_wput(a,COLOR00,0x0123);
 uint32_t before=aga_beam_word(a);state[n-1]^=1;
 assert(!aga_state_load(a,state,n));assert(aga_beam_word(a)==before);
 state[n-1]^=1;state[0]^=1;assert(!aga_state_load(a,state,n));state[0]^=1;
 /* Host ownership and callbacks must not rewind. */
 a->fb_cur=2;a->fb_done=1;pages[0]=0x11223344;
 disk_t *disk=a->dsk;int oldirq=irq_count;
 assert(aga_state_load(a,state,n));
 assert(a->chip==chip&&a->hooks.user==(void*)0x1234&&a->hooks.ipl_changed==irq);
 assert(a->fb[0]==pages&&a->fb[2]==pages+2*AGA_OUT_W*AGA_OUT_H);
 assert(a->fb_count==3&&a->fb_cur==2&&a->fb_done==1&&pages[0]==0x11223344);
 assert(a->dsk==disk&&aga_beam_word(a)==beam&&a->color[0]==color&&a->frame==frame);
 assert(irq_count>oldirq&&last_ipl==aga_get_ipl(a)&&aga_state_intena(a)==0x4020);
 /* Identical future timing/register results after restoring the same point. */
 aga_run_cycles(a,50000);uint32_t future=aga_beam_word(a);int future_frame=a->frame;
 uint16_t future_int=a->intreq;
 assert(aga_state_load(a,state,n));aga_run_cycles(a,50000);
 assert(aga_beam_word(a)==future&&a->frame==future_frame&&a->intreq==future_int);
 assert(aga_state_save(a,state2,n));assert(aga_state_validate(a,state2,n));
 aga_destroy(a);aga_destroy(b);free(chip);free(chip2);free(pages);free(state);free(state2);
 printf("PASS R151A: %zu-byte bounded core state, wrong-size/chip/layout corruption rejection, live hook/disk/triple-page preservation, deterministic 50000 CCK replay\n",n);
 return 0;
}
