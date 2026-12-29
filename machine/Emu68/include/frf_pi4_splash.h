/* SPDX-License-Identifier: MPL-2.0 */
#ifndef FRF_PI4_SPLASH_H
#define FRF_PI4_SPLASH_H
#include <stdint.h>
/* Draw embedded 1280x720 artwork, preserving aspect ratio and row pitch. */
int frf_pi4_draw_splash(void *fb,uint32_t pitch,uint32_t width,uint32_t height);
#endif
