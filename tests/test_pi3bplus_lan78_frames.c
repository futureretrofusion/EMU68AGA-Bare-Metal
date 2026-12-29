#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../machine/Emu68/src/frf_usb/lan95/frf_lan95_frames.h"
int main(void){
uint8_t eth[14]={0x42},tx[32],rx[32]={0};const uint8_t *f=0;size_t n=0;
assert(frf_lan78_pack_tx(tx,sizeof tx,eth,14)==22);
assert(tx[0]==14&&tx[2]==0x40&&tx[8]==0x42);
assert(frf_lan78_pack_tx(tx,12,eth,14)==-1);
assert(frf_lan78_pack_tx(tx,sizeof tx,eth,6)==-1);
rx[0]=18;rx[10]=0x42;
assert(frf_lan78_parse_rx(rx,28,&f,&n)==0&&n==14&&f[0]==0x42);
rx[2]=0x40;assert(frf_lan78_parse_rx(rx,28,&f,&n)==-1);
rx[2]=0;rx[0]=255;assert(frf_lan78_parse_rx(rx,28,&f,&n)==-1);
puts("PASS Pi3B+ LAN7515/LAN7800 framing and bounds");
return 0;
}
