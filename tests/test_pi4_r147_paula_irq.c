/* R147 host regression executes the actual machine/core/src/custom.c implementation.
 * Build: gcc -std=c11 -O2 -Wall -Wextra -ffunction-sections -fdata-sections
 *   -Imachine/core/include -Imachine/core/src tests/test_pi4_r147_paula_irq.c
 *   -Wl,--gc-sections -o /tmp/test_r147_irq && /tmp/test_r147_irq
 *
 * Including custom.c permits calling the static INTENA/INTREQ handlers
 * without replacing their behaviour with a mock implementation. Unrelated
 * renderer/CPU code in that compilation unit is garbage-collected.
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../machine/core/src/custom.c"
static unsigned events,external_writes;
static int last_ipl=-1,trace[64];
static void on_ipl(void *user,int ipl){
 (void)user;
 if(events>=64){fputs("IRQ callback overflow\n",stderr);exit(2);}
 trace[events++]=ipl;
 last_ipl=ipl;
}
static void on_ext(void *user,uint32_t reg,uint16_t value){
 (void)user;
 (void)reg;
 (void)value;
 ++external_writes;
}
static void ck(int x,const char *why){
 if(!x){fprintf(stderr,"FAIL R147 Paula IRQ: %s (ipl=%d, intena=%04x, intreq=%04x)\n",
     why,last_ipl,0,0);exit(2);}
}
int main(void){
 aga_t *a=calloc(1,sizeof(*a));
 ck(a!=NULL,"core allocated");
 a->hooks.ipl_changed=on_ipl;
 a->hooks.ext_write=on_ext;
 a->ipl=0;
 /* Global INTEN is bit 14. It must gate all pending requests. */
 INTREQ_write(a,0xc000u);   /* SET bit14 in INTREQ */
 ck(a->intreq==0x4000,"INTREQ can latch bit14");
 ck(a->ipl==0 && events==0,"master disabled: no IRQ");
 INTENA_write(a,0xc000u);  /* enable master and bit14 */
 ck(a->intena==0x4000,"INTENA master enabled");
 ck(a->ipl==6 && last_ipl==6 && events==1,"bit14 causes level-6");
 INTREQ_write(a,0x4000u);  /* CLEAR bit14 */
 ck(a->intreq==0 && a->ipl==0 && last_ipl==0 && events==2,"ack bit14 clears level-6");
 /* VERTB is level 3; bit14 outranks it when enabled. */
 INTENA_write(a,(uint16_t)(0x8000u | INTF_VERTB));
 aga_intreq_set(a,INTF_VERTB);
 ck(a->ipl==3 && last_ipl==3,"VERTB still level-3");
 INTREQ_write(a,0xc000u);
 ck(a->ipl==6 && last_ipl==6,"bit14 outranks VERTB");
 INTREQ_write(a,0x4000u);
 ck(a->ipl==3 && last_ipl==3,"clear bit14 returns to VERTB level-3");
 INTREQ_write(a,INTF_VERTB);
 ck(a->ipl==0 && last_ipl==0,"ack VERTB returns zero");
 /* Disabling master masks even pending VERTB and bit14. */
 aga_intreq_set(a,INTF_INTEN | INTF_VERTB);
 ck(a->ipl==6,"software INTREQ bit14 set also works");
 INTENA_write(a,0x4000u);
 ck(a->ipl==0 && last_ipl==0,"master off gates IRQ");
 INTENA_write(a,0xc000u);
 ck(a->ipl==6 && last_ipl==6,"pending bit14 resumes with master");
 /* EXTER remains a level-6 source, but must still clear independently. */
 INTENA_write(a,(uint16_t)(0x8000u|INTF_EXTER));
 INTREQ_write(a,0x7fffu); /* clear all including bit14 */
 ck(a->ipl==0 && a->intreq==0,"global ack clears all");
 INTREQ_write(a,(uint16_t)(0x8000u | INTF_EXTER));
 ck(a->ipl==6,"EXTER remains level-6");
 INTREQ_write(a,INTF_EXTER);
 ck(a->ipl==0,"EXTER ack clears");
 /* SET/CLR command bit15 must never appear in stored state. */
 INTREQ_write(a,0x8001u);
 ck((a->intreq&0x8000u)==0 && (a->intreq&1u),"SET/CLR bit15 remains masked");
 INTREQ_write(a,0x7fffu);
 ck(a->ipl==0,"end level zero");
 ck(external_writes>0,"external passthrough callback preserved");
 free(a);
 printf("PASS R147: actual chipset core INTREQ bit14 latch/ack, IPL6, master gate, priority vs VERTB, EXTER and SET/CLR regressions (%u IPL edges)\n",events);
 return 0;
}
