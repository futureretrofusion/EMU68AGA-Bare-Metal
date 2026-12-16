#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "frf_osd_hotkey_latch.h"
static void t(void) {
 frf_osd_hotkey_latch x={0};
 const uint64_t hz=1000000;
 assert(frf_osd_hotkey_step(&x,0,0,1,hz)==0);
 /* Physical F12 pressed while native game is visible: immediate toggle. */
 assert(frf_osd_hotkey_step(&x,1,1,10,hz)==1);
 assert(frf_osd_hotkey_step(&x,1,1,11,hz)==0);
 /* Hotkey during HVS ownership transition waits for next AGA frame. */
 assert(frf_osd_hotkey_step(&x,2,0,200,hz)==0);
 assert(x.pending);
 assert(frf_osd_hotkey_step(&x,2,0,300,hz)==0);
 assert(frf_osd_hotkey_step(&x,2,1,400,hz)==1);
 assert(frf_osd_hotkey_step(&x,2,1,500,hz)==0);
 /* No RTG event may appear minutes later, or during a future game. */
 assert(frf_osd_hotkey_step(&x,3,0,600,hz)==0);
 assert(frf_osd_hotkey_step(&x,3,0,500601,hz)==-1);
 assert(x.pending==0);
 assert(frf_osd_hotkey_step(&x,3,1,500602,hz)==0);
 /* Subsequent native keypress is independent of expired RTG event. */
 assert(frf_osd_hotkey_step(&x,4,1,501000,hz)==1);
 /* Repeated presses during brief startup transitions coalesce. */
 assert(frf_osd_hotkey_step(&x,5,0,502000,hz)==0);
 assert(frf_osd_hotkey_step(&x,6,0,502100,hz)==0);
 assert(frf_osd_hotkey_step(&x,6,1,502300,hz)==1);
 assert(frf_osd_hotkey_step(&x,6,1,502400,hz)==0);
}
int main(void) {t();puts("PASS: RC9 OSD hotkey native/RTG timing, no lost event, no stale toggle");return 0;}
