/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FRF_XINPUT_H
#define FRF_XINPUT_H
#define FRF_XINPUT_DESC 0xf360u     /* in place of a report descriptor's length: a wired Xbox 360 pad */
int frf_native_usb_pad_enable_x360_for(unsigned index);
#endif
