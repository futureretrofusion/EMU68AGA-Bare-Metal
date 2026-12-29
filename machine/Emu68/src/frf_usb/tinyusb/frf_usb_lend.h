/* SPDX-License-Identifier: GPL-2.0-only
 * The ROM's USB driver has the controller, but AmigaOS stands still - a WHDLoad game, a pause: until it goes on, CPU1 reads
 * the keyboards, mice and pads its driver has set up. frf_usb_lend.c. */
#ifndef FRF_USB_LEND_H
#define FRF_USB_LEND_H
#include <stdint.h>
extern int frf_lend_on;                         /* ours has let go for good: the calls below answer, not TinyUSB */
void frf_lend_begin(void);
void frf_lend_step(void);                       /* CPU1, again and again */
int frf_lend_vid_pid(uint8_t addr,uint16_t *vid,uint16_t *pid);
int frf_lend_device(uint8_t addr,void *desc18);
unsigned frf_lend_protocol(uint8_t idx);        /* 0, keyboard 1, mouse 2 */
unsigned frf_lend_report_mode(uint8_t idx);     /* 0 boot, 1 report */
#endif
