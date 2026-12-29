/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FRF_BT_PROBE_H
#define FRF_BT_PROBE_H
#include "frf_bt_hci.h"
enum { FRF_BT_PROBE_RESET, FRF_BT_PROBE_VERSION, FRF_BT_PROBE_ADDRESS,
 FRF_BT_PROBE_BUFFERS, FRF_BT_PROBE_READY, FRF_BT_PROBE_ERROR };
struct frf_bt_probe {
 struct frf_bt_hci hci;
 uint64_t start,deadline,command_timeout;
 uint8_t stage,hci_version,lmp_version,address[6];
 uint16_t revision,manufacturer,subversion,acl_mtu,acl_count;
};
/* Start only with an exclusively owned, configured UART and clean H4 stream. */
int frf_bt_probe_start(struct frf_bt_probe *,uint64_t,uint64_t,uint64_t);
void frf_bt_probe_poll(struct frf_bt_probe *,const struct frf_bt_io *,uint64_t,unsigned);
#endif
