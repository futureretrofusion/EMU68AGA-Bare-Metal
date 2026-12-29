/* SPDX-License-Identifier: GPL-2.0-only
 * USB-MIDI joined to Paula's serial port: bytes between the chipset core and the USB core (CPU1).
 * Two single-producer single-consumer rings; no USB or chipset state crosses over. */
#ifndef FRF_USB_SERIAL_MIDI_H
#define FRF_USB_SERIAL_MIDI_H
#include <stdint.h>
struct frf_midi_link {
    volatile uint8_t to_usb_h,to_usb_t,to_amiga_h,to_amiga_t;   /* head: written by the producer, tail: by the consumer */
    volatile uint8_t present;                                   /* MIDI interfaces plugged in (USB core) */
    volatile uint8_t listening;                                 /* the serial port runs at 31250 baud (chipset core) */
    uint8_t to_usb[256],to_amiga[256];
};
extern struct frf_midi_link frf_midi_link;
/* USB core */
unsigned frf_midi_room(void);                                   /* free bytes toward the Amiga; 256 when it is not listening */
void frf_midi_from_usb(const uint8_t packet[4]);
void frf_midi_service(void (*send)(const uint8_t packet[4]),int (*ready)(void));
#endif
