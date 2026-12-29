/* SPDX-License-Identifier: GPL-2.0-only
 * Bluetooth gamepads on the Pi's own radio: frf_bt.c */
#ifndef FRF_BT_H
#define FRF_BT_H
#include <stdint.h>
void frf_bt_poll(void);                         /* CPU1, as often as it can */
void frf_bt_republish(void);                    /* CPU1: the ports were cleared, what the pads hold goes in again */
/* the menu */
void frf_bt_pair(void);                         /* start; again: stop */
void frf_bt_forget(void);
int  frf_bt_pairing(void);
void frf_bt_keep(uint8_t *to, unsigned room);   /* the paired pads, for the saved settings */
const char *frf_bt_text(int row);               /* 0 the radio and what it does, 1 the pads */
#endif
