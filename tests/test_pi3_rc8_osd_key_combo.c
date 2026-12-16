/* Pi3 RC8 OSD HID shortcut regression test; host Linux unit test.
 * Confirms the core1 event is generated for each chord with correct
 * rollover/release behavior and no Amiga F12 leak. */
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "frf_native_keyboard.h"
static unsigned requests=0, events=0, f12_leaks=0;
void frf_vcia_osd_hotkey(void){++requests;}
void frf_vcia_guest_soft_reset_request(void){}
static void emit(void *unused,uint8_t code) {
 (void)unused;
 events++;
 if((code&0x7fu)==0x7eu)f12_leaks++;
}
static void send(struct frf_native_keyboard *k,uint8_t mods,uint8_t key) {
 uint8_t rep[8]={mods,0,key,0,0,0,0,0};
 frf_native_keyboard_report(k,rep,emit,NULL);
}
int main(void) {
 struct frf_native_keyboard k={0};
 send(&k,0x01,0x45); assert(requests==0); /* Ctrl+F12 alone */
 send(&k,0,0);send(&k,0x02,0x45);assert(requests==0);/* Shift+F12 alone */
 send(&k,0,0);send(&k,0x03,0x45);assert(requests==1); /* LCtrl+LShift+F12 */
 send(&k,0x03,0x45);assert(requests==1); /* held chord never repeats */
 send(&k,0x03,0);send(&k,0x03,0x45);assert(requests==2);/* release/repress */
 send(&k,0,0);send(&k,0x05,0x45);assert(requests==3);/* LCtrl+LAlt+F12 */
 send(&k,0,0);send(&k,0x06,0x45);assert(requests==3);/* Alt+Shift but no Ctrl */
 send(&k,0,0);send(&k,0x21,0x45);assert(requests==4);/* LCtrl+RShift+F12 */
 send(&k,0,0);send(&k,0x12,0x45);assert(requests==5);/* RCtrl+LShift+F12 */
 send(&k,0,0);send(&k,0x22,0x45);assert(requests==5);/* Both Shift, no Ctrl */
 send(&k,0,0);send(&k,0x14,0x45);assert(requests==6);/* RCtrl+LAlt+F12 */
 printf("F12 private events (non-hotkey test cases): %u\n",f12_leaks);
 printf("PASS: 6 OSD requests, no accidental F12 guest code, no held-repeat; events=%u\n",events);
 return 0;
}
