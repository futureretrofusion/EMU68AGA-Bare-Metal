/* SPDX-License-Identifier: GPL-2.0-only
 * Standalone HCI H4 framing and single-command transaction engine.
 * A single owner polls the transport; callbacks never wait for I/O. */
#ifndef FRF_BT_HCI_H
#define FRF_BT_HCI_H
#include <stdint.h>
#define FRF_BT_H4_MAX 1024u
enum { FRF_H4_EVENT=4, FRF_H4_ACL=2, FRF_H4_SCO=3, FRF_H4_ISO=5 };
enum { FRF_BT_IDLE, FRF_BT_TX, FRF_BT_WAIT, FRF_BT_DONE, FRF_BT_FAILED, FRF_BT_TIMEOUT, FRF_BT_IOERR };
struct frf_h4 {
 uint8_t data[FRF_BT_H4_MAX+4]; uint16_t used,need; uint32_t discard;
 uint8_t type,header; uint32_t packets,invalid,oversize;
};
typedef void (*frf_h4_cb)(void *,uint8_t,const uint8_t *,unsigned);
void frf_h4_reset(struct frf_h4 *);
void frf_h4_feed(struct frf_h4 *,uint8_t,frf_h4_cb,void *);
struct frf_bt_hci {
 struct frf_h4 rx;
 uint8_t tx[259], reply[255];
 uint16_t opcode,tx_pos,tx_len,reply_len;
 uint8_t state,status,credits;
 uint64_t start,timeout;
};
struct frf_bt_io {
 void *ctx;
 int (*get)(void *,uint8_t *); /* 1 byte, 0 not ready, -1 error */
 int (*put)(void *,uint8_t); /* 1 accepted, 0 full, -1 error */
};
void frf_bt_hci_init(struct frf_bt_hci *);
int frf_bt_hci_begin(struct frf_bt_hci *,uint16_t,const uint8_t *,unsigned,uint64_t,uint64_t);
/* now and timeout use the caller's monotonic tick units. */
void frf_bt_hci_poll(struct frf_bt_hci *,const struct frf_bt_io *,uint64_t,unsigned,frf_h4_cb,void *);
#endif
