/* FRF snapshot registration helper, derived from AGA-STORM 1.123 states_entry.
 * SPDX-License-Identifier: GPL-2.0-only
 * Use only with matching FRF development kernel. START before WHDLoad
 * allocates its game; STOP after returning to AmigaOS. No file restore yet.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <dos/dos.h>
#include <dos/var.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../machine/arm/frf_snap_status.h"
#define CTRL (*(volatile UWORD *)0xDFF1F2)
#define VAR "FRFSnapSlots"
#define SIZE (40UL<<20)
#define KEEP (64UL<<20)
#ifndef MEMF_REVERSE
#define MEMF_REVERSE (1L<<18)
#endif
static void value(ULONG v){
 for(int i=7;i>=0;i--){unsigned d=(v>>(4*i))&15;CTRL=(UWORD)(0x5C80|(d&1)|((d&14)<<1));}
}
static void cmd(unsigned c){CTRL=(UWORD)(0x5CA0|(c&1)|((c&6)<<1));}
static UWORD status(void){CTRL=0x5CFD;return CTRL;}
int main(int argc,char **argv){
 char b[64];ULONG addr=0,count=0;
 if(argc!=2){puts("Usage: FRFSnap START | STOP | STATUS");return 20;}
 UWORD initial=status();
 if((initial&0xFF00)!=0xA500){puts("Matching FRF snapshot kernel not detected.");return 20;}
 if(!strcmp(argv[1],"STATUS")){
   int st=(initial&0x80)?-(int)(initial&15):(int)(initial&15);
   unsigned slots=(initial>>4)&7;
   const char *reason=frf_snap_readiness(slots,1,st);
   printf("FRFSnap: slots=%u status=%d raw=%04x %s\n",slots,st,initial,reason?reason:"REGISTERED");
   return slots?0:5;
 }
 LONG got=GetVar((STRPTR)VAR,(STRPTR)b,sizeof b-1,GVF_GLOBAL_ONLY);
 if(got>=0){if(got>=(LONG)sizeof b){puts("Slot record too long.");return 20;}b[got]=0;}
 if(!strcmp(argv[1],"STOP")){
   Disable();cmd(0);Enable();
   if(got<0){puts("No registered slots.");return 0;}
   if(sscanf(b,"%x %u",&addr,&count)!=2||!addr||count<1||count>4){
     puts("Invalid slot record; not freeing memory.");return 20;
   }
   /* This ENV record is created only by START; users must not edit it. */
   DeleteVar((STRPTR)VAR,GVF_GLOBAL_ONLY);
   FreeMem((APTR)addr,count*SIZE);
   puts("Slots detached and released. This development build has no file restore.");
   return 0;
 }
 if(strcmp(argv[1],"START")){puts("Usage: FRFSnap START | STOP | STATUS");return 20;}
 if(got>=0){puts("Existing slots: run STOP first.");return 20;}
 struct ExecBase *eb=*(struct ExecBase **)4;
 count=4;
 while(count&&AvailMem(MEMF_FAST|MEMF_LARGEST)<count*SIZE+KEEP)count--;
 if(!count){puts("Insufficient Fast RAM; no slots registered.");return 20;}
 APTR mem=AllocMem(count*SIZE,MEMF_FAST|MEMF_REVERSE);
 if(!mem){puts("Allocation failed.");return 20;}
 snprintf(b,sizeof b,"%x %u",(ULONG)mem,count);
 if(!SetVar((STRPTR)VAR,(STRPTR)b,-1,GVF_GLOBAL_ONLY)){
   FreeMem(mem,count*SIZE);puts("Cannot create slot record.");return 20;
 }
 for(ULONG i=0;i<count;i++)*(volatile ULONG *)((UBYTE*)mem+i*SIZE)=0;
 printf("FRFSnap: %u slots at %08x; requesting baseline.\n",count,(ULONG)mem);
 Forbid();Disable();cmd(0);
 for(struct MemHeader *h=(struct MemHeader *)eb->MemList.lh_Head;h->mh_Node.ln_Succ;h=(struct MemHeader*)h->mh_Node.ln_Succ){
   if(!(h->mh_Attributes&MEMF_CHIP)&&(ULONG)h->mh_Lower>=0x01000000UL){value((ULONG)h);cmd(2);}
 }
 value((ULONG)mem);cmd(1);value(SIZE|count);cmd(4);cmd(3);
 UWORD st=0;
 /* The dispatch boundary handles cmd(3); wait with OS allocations frozen. */
 for(ULONG tries=0;tries<200000;tries++){
   st=status();
   if((st&0xFF00)!=0xA500||(st&0x80)||(st&15)==1)break;
 }
 int ok=(st&0xFF00)==0xA500&&!(st&0x80)&&(st&15)==1&&((st>>4)&7)==count;
 if(!ok)cmd(0);
 Enable();Permit();
 if(!ok){
   DeleteVar((STRPTR)VAR,GVF_GLOBAL_ONLY);FreeMem(mem,count*SIZE);
   int reason=(st&0x80)?-(int)(st&15):(int)(st&15);
   const char *why=frf_snap_readiness(0,1,reason);
   printf("Registration refused: raw=%04x code=%d %s\n",st,reason,why?why:"UNKNOWN");
   return 20;
 }
 puts("Save/Load slots registered.");
 return 0;
}
