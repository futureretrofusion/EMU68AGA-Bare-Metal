/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FRF_LAN95_FRAMES_H
#define FRF_LAN95_FRAMES_H
#include <stddef.h>
#include <stdint.h>
typedef void (*frf_lan95_rx_cb)(const uint8_t *, size_t, void *);
int frf_lan95_pack_tx(uint8_t *, size_t, const uint8_t *, size_t);
int frf_lan95_parse_rx(const uint8_t *, size_t, frf_lan95_rx_cb, void *);
struct frf_net_ring;
int frf_lan95_receive_to_ring(const uint8_t *,size_t,struct frf_net_ring *);
int frf_lan95_transmit_from_ring(struct frf_net_ring *,uint8_t *,size_t);
int frf_lan78_pack_tx(uint8_t *,size_t,const uint8_t *,size_t);
int frf_lan78_parse_rx(const uint8_t *,size_t,const uint8_t **,size_t *);
#endif
