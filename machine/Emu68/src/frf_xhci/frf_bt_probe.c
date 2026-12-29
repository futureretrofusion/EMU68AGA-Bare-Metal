/* SPDX-License-Identifier: GPL-2.0-only
 * Minimal controller identification; no discoverability, pairing or firmware writes. */
#include "frf_bt_probe.h"
#include <string.h>
static uint16_t le16(const uint8_t *p){return p[0]|((uint16_t)p[1]<<8);}
static const uint16_t commands[]={0x0c03,0x1001,0x1009,0x1005};
int frf_bt_probe_start(struct frf_bt_probe *p,uint64_t now,uint64_t overall,uint64_t per_command)
{
 if(!p||!overall||!per_command)return 0;
 memset(p,0,sizeof *p);frf_bt_hci_init(&p->hci);
 p->start=now;p->deadline=overall;p->command_timeout=per_command;
 return frf_bt_hci_begin(&p->hci,commands[0],0,0,now,per_command);
}
void frf_bt_probe_poll(struct frf_bt_probe *p,const struct frf_bt_io *io,uint64_t now,unsigned budget)
{
 if(p->stage>=FRF_BT_PROBE_READY)return;
 if(now-p->start>=p->deadline){p->stage=FRF_BT_PROBE_ERROR;return;}
 frf_bt_hci_poll(&p->hci,io,now,budget,0,0);
 if(p->hci.state==FRF_BT_FAILED||p->hci.state==FRF_BT_TIMEOUT||p->hci.state==FRF_BT_IOERR){
  p->stage=FRF_BT_PROBE_ERROR;return;
 }
 if(p->hci.state!=FRF_BT_DONE)return;
 const uint8_t *r=p->hci.reply;unsigned n=p->hci.reply_len;
 switch(p->stage){
 case FRF_BT_PROBE_RESET:if(n!=1)goto fail;break;
 case FRF_BT_PROBE_VERSION:
  if(n!=9)goto fail;
  p->hci_version=r[1];p->revision=le16(r+2);p->lmp_version=r[4];
  p->manufacturer=le16(r+5);p->subversion=le16(r+7);break;
 case FRF_BT_PROBE_ADDRESS:
  if(n!=7)goto fail;
  memcpy(p->address,r+1,6);break;
 case FRF_BT_PROBE_BUFFERS:
  if(n!=8)goto fail;
  p->acl_mtu=le16(r+1);p->acl_count=le16(r+4);
  /* Identification can succeed with zero BR/EDR buffers on LE-only hardware. */
  break;
 default:goto fail;
 }
 if(++p->stage==FRF_BT_PROBE_READY)return;
 if(frf_bt_hci_begin(&p->hci,commands[p->stage],0,0,now,p->command_timeout))return;
fail:p->stage=FRF_BT_PROBE_ERROR;
}
