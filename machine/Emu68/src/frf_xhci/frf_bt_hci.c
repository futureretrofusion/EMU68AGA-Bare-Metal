/* SPDX-License-Identifier: GPL-2.0-only */
#include "frf_bt_hci.h"
#include <string.h>
void frf_h4_reset(struct frf_h4 *p){memset(p,0,sizeof *p);}
static void clear_packet(struct frf_h4 *p){p->type=p->header=0;p->used=p->need=0;}
void frf_h4_feed(struct frf_h4 *p,uint8_t c,frf_h4_cb cb,void *ctx)
{
 if(p->discard){--p->discard;return;}
 if(!p->type){
  switch(c){case FRF_H4_EVENT:p->header=2;break;case FRF_H4_ACL:case FRF_H4_ISO:p->header=4;break;case FRF_H4_SCO:p->header=3;break;default:p->invalid++;return;}
  p->type=c;p->used=0;p->need=p->header;return;
 }
 p->data[p->used++]=c;
 if(p->used==p->header){
  unsigned len=p->type==FRF_H4_EVENT?p->data[1]:p->type==FRF_H4_SCO?p->data[2]:
   (unsigned)p->data[2]|((unsigned)p->data[3]<<8);
  if(p->type==FRF_H4_ISO)len&=0x3fffu;
  if(len>FRF_BT_H4_MAX){p->oversize++;p->discard=len;clear_packet(p);return;}
  p->need=(uint16_t)(len+p->header);
 }
 if(p->used==p->need){p->packets++;if(cb)cb(ctx,p->type,p->data,p->used);clear_packet(p);}
}
void frf_bt_hci_init(struct frf_bt_hci *s){memset(s,0,sizeof *s);s->credits=1;}
int frf_bt_hci_begin(struct frf_bt_hci *s,uint16_t op,const uint8_t *arg,unsigned n,uint64_t now,uint64_t timeout)
{
 if(s->state==FRF_BT_TX||s->state==FRF_BT_WAIT||s->state==FRF_BT_TIMEOUT||s->state==FRF_BT_IOERR||
 !s->credits||!timeout||n>255||(!arg&&n))return 0;
 s->opcode=op;s->tx[0]=1;s->tx[1]=(uint8_t)op;s->tx[2]=(uint8_t)(op>>8);s->tx[3]=(uint8_t)n;
 if(n)memcpy(s->tx+4,arg,n);
 s->tx_len=n+4;s->tx_pos=s->reply_len=0;s->status=255;s->start=now;s->timeout=timeout;s->state=FRF_BT_TX;
 --s->credits;return 1;
}
struct rx_context{struct frf_bt_hci *s;frf_h4_cb cb;void *user;};
static void receive(void *ptr,uint8_t type,const uint8_t *p,unsigned n)
{
 struct rx_context *r=ptr;struct frf_bt_hci *s=r->s;
 if(type==FRF_H4_EVENT&&n>=2){
  if(p[0]==0x0e&&n>=5){
   s->credits=p[2];uint16_t op=p[3]|((uint16_t)p[4]<<8);
   if(s->state==FRF_BT_WAIT&&op==s->opcode&&n>=6){
    s->status=p[5];s->reply_len=(uint16_t)(n-5);memcpy(s->reply,p+5,s->reply_len);
    s->state=s->status?FRF_BT_FAILED:FRF_BT_DONE;return;
   }
  }else if(p[0]==0x0f&&n==6){
   s->credits=p[3];uint16_t op=p[4]|((uint16_t)p[5]<<8);
   if(s->state==FRF_BT_WAIT&&op==s->opcode&&p[2]){
    s->status=p[2];s->state=FRF_BT_FAILED;return;
   }
   /* Successful Command Status is not Command Complete. Deliver it
    * to the caller; this initial engine handles complete-based commands. */
  }
 }
 if(r->cb)r->cb(r->user,type,p,n);
}
void frf_bt_hci_poll(struct frf_bt_hci *s,const struct frf_bt_io *io,uint64_t now,unsigned budget,frf_h4_cb cb,void *user)
{
 if(!io||!io->get||!io->put||s->state==FRF_BT_TIMEOUT||s->state==FRF_BT_IOERR)return;
 if((s->state==FRF_BT_TX||s->state==FRF_BT_WAIT)&&now-s->start>=s->timeout){s->state=FRF_BT_TIMEOUT;return;}
 if(budget>256)budget=256;
 struct rx_context r={s,cb,user};
 while(budget--){
  int progress=0;
  if(s->state==FRF_BT_TX){
   int rc=io->put(io->ctx,s->tx[s->tx_pos]);
   if(rc<0){s->state=FRF_BT_IOERR;return;}
   if(rc){progress=1;if(++s->tx_pos==s->tx_len)s->state=FRF_BT_WAIT;}
  }
  uint8_t c;
  int rc=io->get(io->ctx,&c);
  if(rc<0){s->state=FRF_BT_IOERR;return;}
  if(rc){frf_h4_feed(&s->rx,c,receive,&r);progress=1;}
  if(!progress)break;
 }
}
