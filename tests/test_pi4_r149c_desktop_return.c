#include <assert.h>
#include <stdio.h>
#include "../machine/arm/frf_rtg_handoff.h"
int main(void) {
 frf_desktop_return d={0};
 assert(!frf_desktop_return_step(&d,1,0,0,0x10000,0x4000,0));
 assert(!frf_desktop_return_step(&d,0,1,1,0x20000,0x9000,0));
 for(int i=0;i<6000;i++)
  assert(!frf_desktop_return_step(&d,0,1,0,0x20000,0,0));
 assert(!frf_desktop_return_step(&d,0,1,0,0x10000,0,0));
 assert(frf_desktop_return_step(&d,0,1,0,0x10000,0,0));
 assert(!frf_desktop_return_step(&d,1,0,0,0x10000,0x4000,0));
 assert(!frf_desktop_return_step(&d,0,1,1,0x10000,0x9000,0));
 for(int i=0;i<6000;i++)
  assert(!frf_desktop_return_step(&d,0,1,0,0x10000,0,0));
 assert(!frf_desktop_return_step(&d,0,1,0,0x10000,0x4000,0));
 assert(frf_desktop_return_step(&d,0,1,0,0x10000,0x4000,0));
 assert(frf_desktop_return_step(&d,0,1,1,0x10000,0,1));
 assert(frf_desktop_return_step(&d,0,0,1,0x10000,0,0));
 assert(frf_desktop_return_step(&d,0,0,0,0x10000,0,0));
 assert(!frf_desktop_return_step(&d,1,0,0,0x10000,0x4000,0));
 frf_desktop_return e={0};
 assert(!frf_desktop_return_step(&e,0,0,0,0,0,0)); /* firmware */
 assert(!e.known);
 assert(!frf_desktop_return_step(&e,1,0,0,0x10000,0x4000,0));
 for(int i=0;i<20;i++) assert(!frf_desktop_return_step(&e,1,0,0,0x20000,0x9000,0));
 assert(e.os_vbr==0x10000);
 for(int i=0;i<110;i++) assert(!frf_desktop_return_step(&e,1,0,0,0x30000,0x5000,0));
 assert(e.os_vbr==0x30000 && e.os_copper==0x5000);
 puts("PASS R149C: VBR and NoVBRMove Copper restore, 12000 blank frames held, explicit cleanup and rearm");
}
