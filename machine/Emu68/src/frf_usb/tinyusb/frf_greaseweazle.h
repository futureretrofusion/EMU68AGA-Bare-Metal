/* SPDX-License-Identifier: GPL-2.0-only
 * A Greaseweazle on USB with a real floppy drive behind it: a disk into an ADF
 * slot of the menu and back. Commands come from the 68k core, the work is done
 * by the USB core. */
#ifndef FRF_GREASEWEAZLE_H
#define FRF_GREASEWEAZLE_H
#include <stdint.h>
enum { GW_IDLE, GW_READING, GW_WRITING, GW_READ_DONE, GW_WRITE_DONE, GW_FAILED };
struct frf_gw_state { uint8_t present, state, error, unit, major, minor; int16_t track; uint16_t unreadable; };
#define FRF_GW_TRACKS 160
#define FRF_GW_SIZE   901120u
#define FRF_GW_BUFFER 0x80000u                                  /* one track's flux, read or to write */
void frf_gw_get(struct frf_gw_state *s);
const char *frf_gw_error_text(int error);
/* 0 no, busy or not there; 1 started. image: FRF_GW_SIZE bytes, it stays the
   driver's until the state is no longer reading or writing. */
int  frf_gw_start(int write, int unit, uint8_t *image, uint8_t *flux);
void frf_gw_cancel(void);
/* USB core */
void frf_gw_service(uint32_t now_ms);
extern void frf_gw_changed(int finished);                       /* aga_glue.c, on the USB core */
#endif
