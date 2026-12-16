/* Pi3 RC7 USB HID keyboard latching and mapping regression tests.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "frf_native_keyboard.h"
#include "frf_amiga_keymap.h"
static uint8_t events[128];static unsigned nevents,guest_resets;
void frf_vcia_guest_soft_reset_request(void){++guest_resets;}
void frf_vcia_osd_hotkey(void){}
static void put(void *ctx,uint8_t raw) {(void)ctx;assert(nevents<128);events[nevents++]=raw;}
static void run(struct frf_native_keyboard *s,uint8_t mod,uint8_t key){
 uint8_t report[8]={0};report[0]=mod;report[2]=key;
 frf_native_keyboard_report(s,report,put,0);
}
static void expect(const uint8_t *e,unsigned n){
 assert(nevents==n);
 for(unsigned i=0;i<n;i++){
  if(events[i]!=e[i]) fprintf(stderr,"event %u: got %02x expected %02x\n",i,events[i],e[i]);
  assert(events[i]==e[i]);
 }
 nevents=0;
}
#define EXPECT(...) do{const uint8_t seq[]={__VA_ARGS__};expect(seq,sizeof seq);}while(0)
static void none(void){assert(nevents==0);}
int main(void){
 struct frf_native_keyboard s={0};
 /* Physical PC CapsLock down/up = one Amiga make; second press = break. */
 run(&s,0,0x39);EXPECT(0x62);assert(s.caps_latched==1);
 run(&s,0,0);none();
 run(&s,0,0x04);EXPECT(0x20); /* 'A' while locked */
 run(&s,0,0);EXPECT(0xa0);
 run(&s,0,0x39);EXPECT(0xe2);assert(s.caps_latched==0);
 run(&s,0,0);none();
 /* Held CapsLock must not autorepeat across identical reports. */
 run(&s,0,0x39);EXPECT(0x62);
 run(&s,0,0x39);none();
 run(&s,0,0);none();
 run(&s,0,0x39);EXPECT(0xe2);
 run(&s,0,0);none();
 /* Right Ctrl does NOT collide with Left Ctrl. */
 run(&s,0x01,0);EXPECT(0x63);
 run(&s,0x11,0);EXPECT(0x67);
 run(&s,0x10,0);EXPECT(0xe3);
 run(&s,0,0);EXPECT(0xe7);
 /* RGUI and RCtrl are aliases for same Amiga RIGHT key. */
 run(&s,0x10,0);EXPECT(0x67);
 run(&s,0x90,0);none();
 run(&s,0x80,0);none();
 run(&s,0,0);EXPECT(0xe7);
 /* Left GUI and PC Menu map to Left Amiga; no change to LAlt. */
 run(&s,0x08,0);EXPECT(0x66);
 run(&s,0,0);EXPECT(0xe6);
 run(&s,0,0x65);EXPECT(0x66);
 run(&s,0,0);EXPECT(0xe6);
 run(&s,0x04,0);EXPECT(0x64);
 run(&s,0,0);EXPECT(0xe4);
 /* Test against HID rollover: no spuriously released keys. */
 run(&s,0,0x39);EXPECT(0x62);
 uint8_t rollover[8]={0};rollover[2]=0x01;
 frf_native_keyboard_report(&s,rollover,put,0);none();
 assert(s.caps_latched==1);
 frf_native_keyboard_disconnect(&s,put,0);EXPECT(0xe2);
 assert(s.caps_latched==0);
 /* Pure translation also used by the USPi fallback */
 uint8_t locked=0;assert(frf_amiga_caps_toggle(&locked)==0x62);
 assert(frf_amiga_caps_toggle(&locked)==0xe2);
 frf_amiga_mod_delta(0,0x11,put,0);EXPECT(0x63,0x67);
 frf_amiga_mod_delta(0x11,0,put,0);EXPECT(0xe3,0xe7);
 /* Keyboard with no Windows key: LCtrl + Menu + RCtrl reset. */
 run(&s,0x11,0x65);EXPECT(0x63,0x67,0x66);
 assert(guest_resets==1);
 run(&s,0x11,0x65);none();assert(guest_resets==1);
 run(&s,0,0);EXPECT(0xe3,0xe7,0xe6);
 /* Standard keyboard: LCtrl + LGUI + RGUI also resets. */
 run(&s,0x89,0);EXPECT(0x63,0x66,0x67);
 assert(guest_resets==2);
 run(&s,0,0);EXPECT(0xe3,0xe6,0xe7);
 puts("PASS: CapsLock latch/make-break, RCtrl=Right Amiga, LCtrl isolated, Menu+RCtrl reset, RGUI alias, disconnect, rollover");
 return 0;
}
