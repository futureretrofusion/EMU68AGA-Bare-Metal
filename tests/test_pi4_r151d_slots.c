#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../machine/arm/frf_snap_slot.h"
int main(void){
 struct frf_slot_header h={0};struct frf_snap_range g={0x1000ff8,0x1008};
 h.magic=FRF_SLOT_MAGIC;h.version=FRF_SLOT_VERSION;h.session=7;h.pc=0x1001000;h.slave=0x1001000;
 h.ctx_bytes=256;h.cia_bytes=96;h.aga_bytes=2048;h.chip_bytes=4096;h.nranges=1;h.ranges[0]=g;
 assert(frf_slot_layout(&h,FRF_SLOT_BYTES));
 size_t n=h.bytes-FRF_SLOT_HDR_BYTES;uint8_t *payload=malloc(n);assert(payload);
 for(size_t i=0;i<n;i++)payload[i]=(uint8_t)i;
 h.checksum=frf_slot_hash(payload,n);h.header_checksum=frf_slot_header_hash(&h);
 #define VALID() frf_slot_validate(&h,FRF_SLOT_BYTES,7,0x1001000,0,&g,1,256,96,2048,4096,payload)
 assert(VALID());
 payload[100]^=1;assert(!VALID());payload[100]^=1;
 h.pc^=2;assert(!VALID());h.pc^=2;
 h.bytes++;assert(!VALID());h.bytes--;
 h.magic=0;assert(!VALID());h.magic=FRF_SLOT_MAGIC;
 h.session++;assert(!VALID());h.session--;
 g.addr+=4096;assert(!VALID());g.addr-=4096;
 assert(VALID());free(payload);
 puts("PASS R151D: slot layout, header and payload integrity, stale session and changed allocation rejection");
}
