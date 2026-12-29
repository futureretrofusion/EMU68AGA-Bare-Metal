/* SPDX-License-Identifier: GPL-2.0-only
 * LAN95xx native packet framing <-> FRF SPSC Ethernet ring.
 * No USB transfers, guest SANA-II registration or cache ownership here.
 */
#include "frf_lan95_frames.h"
#include "../../frf_net/frf_net_bridge.h"
struct lan95_rx_context { struct frf_net_ring *ring; int dropped; };
static void recv_cb(const uint8_t *frame,size_t length,void *opaque){
struct lan95_rx_context *ctx=(struct lan95_rx_context *)opaque;
if(frf_net_push(ctx->ring,frame,(uint32_t)length)!=0)ctx->dropped++;
}
int frf_lan95_receive_to_ring(const uint8_t *buf,size_t n,struct frf_net_ring *ring){
if(!ring)return -1;
struct lan95_rx_context ctx={ring,0};
int rc=frf_lan95_parse_rx(buf,n,recv_cb,&ctx);
return rc<0?rc:rc-ctx.dropped;
}
int frf_lan95_transmit_from_ring(struct frf_net_ring *ring,uint8_t *out,size_t cap){
uint8_t frame[FRF_NET_MAX_ETHERNET_FRAME];
uint32_t n=0;
if(!ring||!out||cap<FRF_NET_MAX_ETHERNET_FRAME+8u)return -1;
int got=frf_net_pop(ring,frame,sizeof frame,&n);
if(got<=0)return got;
return frf_lan95_pack_tx(out,cap,frame,n);
}
