#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "frf_xpad_360_wireless.h"
static const uint8_t wired[20]={
    0x00,0x14,0x08,0x10,  0x00,0x00,0x70,0x17, 0x90,0xe8,
    0x00,0x00,0x00,0x00, 0,0,0,0,0,0
};
int main(void) {
    frf_xpad_360_buttons b={0};
    assert(frf_xpad_360_unpack(0,wired,sizeof(wired),&b));
    assert(b.dpad==8 && b.face==0x10);
    assert(b.x==6000 && b.y==-6000);
    uint8_t receiver[32]={0x00,0x01,0x00,0xf0};
    memcpy(receiver+4,wired,20);
    receiver[5]=0x13;
    assert(frf_xpad_360_unpack(1,receiver,sizeof(receiver),&b));
    assert(b.dpad==8 && b.face==0x10 && b.x==6000 && b.y==-6000);
    assert(!frf_xpad_360_unpack(1,receiver,17,&b));
    assert(!frf_xpad_360_unpack(0,receiver,sizeof(receiver),&b));
    receiver[0]=0x08;receiver[1]=0x80;
    int connected=-1;
    assert(frf_xpad_360_receiver_presence(receiver,32,&connected));
    assert(connected==1);
    assert(!frf_xpad_360_unpack(1,receiver,32,&b));
    receiver[1]=0x00;
    assert(frf_xpad_360_receiver_presence(receiver,32,&connected));
    assert(connected==0);
    receiver[1]=0x45;
    assert(!frf_xpad_360_receiver_presence(receiver,32,&connected));
    assert(!frf_xpad_360_receiver_presence(receiver,0,&connected));
    assert(!frf_xpad_360_receiver_presence(NULL,32,&connected));
    assert(!frf_xpad_360_receiver_presence(receiver,32,NULL));
    receiver[0]=0;receiver[1]=1;receiver[5]=0x13;
    assert(frf_xpad_360_unpack(1,receiver,sizeof(receiver),&b));
    receiver[5]=0x14;
    assert(!frf_xpad_360_unpack(1,receiver,sizeof(receiver),&b));
    puts("PASS X360 receiver join/leave, 00 13 payload offset, wired 00 14, short frame guards");
    return 0;
}
