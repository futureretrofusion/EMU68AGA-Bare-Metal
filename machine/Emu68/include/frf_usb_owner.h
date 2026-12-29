/* SPDX-License-Identifier: GPL-2.0-only
 * Who drives the Pi's USB controller: our worker on CPU1, or the USB stack in the Amiga's ROM (Neptune). Never both. */
#ifndef FRF_USB_OWNER_H
#define FRF_USB_OWNER_H
extern volatile int frf_usb_now, frf_usb_next;  /* 0 ours, 1 the ROM's */
int  frf_usb_pending(void);
void frf_usb_owner_apply(void);                 /* CPU0, with nothing of the 68k running */
/* CPU1 */
int  frf_usb_stop_wanted(void);
int  frf_usb_stop_begin(void);                  /* 1: go on, CPU0 waits for frf_usb_stop_done() */
void frf_usb_stop_done(void);
/* frf_kick.c */
void frf_kick_keys(int on);
void frf_kick_taken(int yes);
int  frf_kick_usb(int show);                    /* the ROM's own USB driver: -1 only look, 0 hide, 1 show; how many there are */
#endif
