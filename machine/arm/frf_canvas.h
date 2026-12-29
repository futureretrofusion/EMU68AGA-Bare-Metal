/* A small picture in Amiga pens, and how it gets onto a 32-bit one.
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * The settings window is drawn at one byte a pixel in ordinary cached memory,
 * at its own size. Only what differs from the picture on screen is then turned
 * into 32-bit pixels: moving a selection writes two rows of gadgets, not a
 * megabyte. No hardware here: tests/ uses this file as it is.
 */
#ifndef FRF_CANVAS_H
#define FRF_CANVAS_H
#include <stdint.h>
#include "frf_logo.h"

enum { PEN_GREY, PEN_BLACK, PEN_WHITE, PEN_BLUE, PEN_RED, PEN_YELLOW, PEN_GREEN, PEN_COUNT };
static const uint32_t cv_rgb[PEN_COUNT] = {
    0xFFAAAAAAu, 0xFF000000u, 0xFFFFFFFFu, 0xFF6688BBu, 0xFFFF4040u, 0xFFFFD040u, 0xFF60FF60u,
};
struct canvas { uint8_t *px; int w, h; };
static inline uint32_t cv_colour(unsigned pen)
{
    return pen < PEN_COUNT ? cv_rgb[pen] : pen - PEN_LOGO < FRF_LOGO_COLOURS ? frf_logo_rgb[pen - PEN_LOGO] : cv_rgb[0];
}
/* A picture in pens; pen 0 of it is see-through. */
static void cv_image(const struct canvas *c, int x, int y, const uint8_t *from, int w, int h)
{
    for (int r = 0; r < h; r++)
        for (int k = 0; k < w; k++) {
            uint8_t pen = *from++;
            if (pen && y + r >= 0 && y + r < c->h && x + k >= 0 && x + k < c->w) c->px[(y + r) * c->w + x + k] = pen;
        }
}

static void cv_rect(const struct canvas *c, int x, int y, int w, int h, int pen)
{
    int x1 = x + w, y1 = y + h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > c->w) x1 = c->w;
    if (y1 > c->h) y1 = c->h;
    const uint64_t eight = 0x0101010101010101ull * (uint8_t)pen;
    for (; y < y1; y++) {
        uint8_t *p = c->px + y * c->w + x, *end = c->px + y * c->w + x1;
        while (p < end && ((uintptr_t)p & 7)) *p++ = (uint8_t)pen;
        for (; end - p >= 8; p += 8) *(uint64_t *)(void *)p = eight;
        while (p < end) *p++ = (uint8_t)pen;
    }
}

/* A picture of bits, most significant first, w of them to a row of 16. */
static void cv_bits(const struct canvas *c, int x, int y, const uint16_t *rows, int w, int n, int pen)
{
    for (int r = 0; r < n; r++) {
        if (y + r < 0 || y + r >= c->h) continue;
        uint8_t *line = c->px + (y + r) * c->w;
        for (int k = 0; k < w; k++)
            if ((rows[r] << k) & 0x8000 && x + k >= 0 && x + k < c->w) line[x + k] = (uint8_t)pen;
    }
}

/* Fixed-pitch text, 8 x 8 cells, at most max characters. */
static void cv_text(const struct canvas *c, const uint8_t (*font)[8], int x, int y, const char *s, int max, int pen)
{
    for (int i = 0; i < max && s[i]; i++) {
        unsigned g = (unsigned char)s[i] - 0x20u;
        uint16_t cell[8];
        for (int r = 0; r < 8; r++) cell[r] = (uint16_t)(font[g < 95u ? g : '?' - 0x20][r] << 8);
        cv_bits(c, x + 8 * i, y, cell, 8, 8, pen);
    }
}

/* One row in 32 bits, every pixel sx wide, sy rows high. pitch in pixels. */
static void cv_expand(const uint8_t *from, int w, uint32_t *to, int pitch, int sx, int sy)
{
    for (int k = 0; k < sy; k++) {
        uint32_t *d = to + k * pitch;
        for (int x = 0; x < w; x++) {
            uint32_t v = cv_colour(from[x]);
            for (int n = 0; n < sx; n++) *d++ = v;
        }
    }
}
static int cv_row_same(const uint8_t *a, const uint8_t *b, int w)
{
    int i = 0;
    for (; i + 8 <= w; i += 8) if (*(const uint64_t *)(const void *)(a + i) != *(const uint64_t *)(const void *)(b + i)) return 0;
    for (; i < w; i++) if (a[i] != b[i]) return 0;
    return 1;
}
#endif
