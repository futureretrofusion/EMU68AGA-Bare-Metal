#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../machine/Emu68/src/frf_usb/lan95/frf_lan95_frames.h"
#include "../machine/Emu68/src/frf_net/frf_net_bridge.h"
static int count;
static void receive(const uint8_t *f,size_t n,void *user){
(void)user;assert(n==14&&f[0]==0xab);count++;
}
int main(void){
uint8_t eth[14]={0xab},tx[32],rx[48]={0};
assert(frf_lan95_pack_tx(tx,sizeof tx,eth,14)==22);
assert(tx[0]==14&&tx[1]==0x30&&tx[4]==14&&tx[8]==0xab);
assert(frf_lan95_pack_tx(tx,20,eth,14)==-1);
assert(frf_lan95_pack_tx(tx,sizeof tx,eth,5)==-1);
rx[2]=18;rx[4]=0xab;
assert(frf_lan95_parse_rx(rx,24,receive,0)==1&&count==1);
for(int i=0;i<24;i++)rx[24+i]=rx[i];
assert(frf_lan95_parse_rx(rx,48,receive,0)==2&&count==3);
rx[1]=0x80;assert(frf_lan95_parse_rx(rx,24,receive,0)==0);
rx[1]=0;rx[2]=255;assert(frf_lan95_parse_rx(rx,24,receive,0)==-1);
struct frf_net_ring ring={0};uint8_t large[1526]={0};
rx[2]=18;rx[1]=0;rx[4]=0xab;
assert(frf_lan95_receive_to_ring(rx,24,&ring)==1);
assert(frf_lan95_transmit_from_ring(&ring,large,sizeof large)==22);
assert(large[8]==0xab);
puts("PASS LAN95 TX/RX framing plus FRF network ring");
return 0;
}
