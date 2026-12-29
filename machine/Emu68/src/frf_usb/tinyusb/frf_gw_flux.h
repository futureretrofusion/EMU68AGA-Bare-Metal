/* SPDX-License-Identifier: GPL-2.0-only
 *
 * Amiga double density tracks as a Greaseweazle sends and wants them: a byte
 * stream of times between flux changes. The stream's encoding is that of the
 * Greaseweazle host tools (Keir Fraser, public domain); the code is ours. Only
 * arithmetic here - tests/test_greaseweazle.c runs it on a PC.
 */
#ifndef FRF_GW_FLUX_H
#define FRF_GW_FLUX_H
#include <stdint.h>
#include <stddef.h>

#define GW_SECTORS   11
#define GW_TRACK     (GW_SECTORS * 512)
#define GW_ALL       ((1u << GW_SECTORS) - 1u)
#define GW_SECTOR_LONGS 270             /* after the sync: header, label, two checksums, data */

struct gw_rx {
    uint32_t shift;                     /* the last 32 bits */
    int n;                              /* bits of a sector so far, -1: looking for the sync */
    uint32_t w[GW_SECTOR_LONGS];
    int track;
    uint8_t *out;                       /* 11 x 512 bytes */
    uint32_t have;                      /* sectors read well */
    unsigned bad;                       /* headers or data that failed */
};

static inline uint32_t gw_join(uint32_t odd, uint32_t even) { return ((odd & 0x55555555u) << 1) | (even & 0x55555555u); }

static void gw_sector(struct gw_rx *r)
{
    const uint32_t *w = r->w;
    uint32_t info = gw_join(w[0], w[1]), hc = 0, dc = 0;
    unsigned s = (info >> 8) & 255u;
    for (int i = 0; i < 10; i++) hc ^= w[i];
    if ((info >> 24) != 0xffu || (hc & 0x55555555u) != gw_join(w[10], w[11]) ||
        ((info >> 16) & 255u) != (unsigned)r->track || s >= GW_SECTORS) { r->bad++; return; }
    if (r->have >> s & 1u) return;
    for (int i = 14; i < GW_SECTOR_LONGS; i++) dc ^= w[i];
    if ((dc & 0x55555555u) != gw_join(w[12], w[13])) { r->bad++; return; }
    for (int i = 0; i < 128; i++) {
        uint32_t v = gw_join(w[14 + i], w[142 + i]);
        uint8_t *p = r->out + s * 512u + 4u * (unsigned)i;
        p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
    }
    r->have |= 1u << s;
}
static inline void gw_bit(struct gw_rx *r, uint32_t b)
{
    r->shift = r->shift << 1 | b;
    if (r->n >= 0 && (++r->n & 31) == 0) {
        r->w[r->n / 32 - 1] = r->shift;
        if (r->n == GW_SECTOR_LONGS * 32) { r->n = -1; gw_sector(r); return; }
    }
    if (r->shift == 0x44894489u) r->n = 0;
}

/* The clock is recovered from the flux: a change that comes early or late pulls
   the bit cell's length a little and its phase more. Times are 24.8 ticks. */
struct gw_clock { int32_t nominal, cell, acc; };
static inline void gw_change(struct gw_clock *k, struct gw_rx *r, uint32_t ticks)
{
    int n = 0;
    if (ticks > 0x100000u) { k->acc = 0; r->n = -1; return; }           /* an unformatted stretch */
    k->acc += (int32_t)(ticks << 8);
    while (k->acc > k->cell / 2) { k->acc -= k->cell; if (++n < 40) { if (k->acc > k->cell / 2) gw_bit(r, 0); } }
    if (!n) return;                                                     /* a spike: part of the next one */
    gw_bit(r, 1);
    if (n <= 4) k->cell += k->acc / (20 * n);
    else k->cell += (k->nominal - k->cell) / 20;
    if (k->cell < k->nominal - k->nominal / 10) k->cell = k->nominal - k->nominal / 10;
    if (k->cell > k->nominal + k->nominal / 10) k->cell = k->nominal + k->nominal / 10;
    k->acc = k->acc * 2 / 5;
}
static inline uint32_t gw_n28(const uint8_t *p)
{
    return (uint32_t)(p[0] & 254) >> 1 | (uint32_t)(p[1] & 254) << 6 | (uint32_t)(p[2] & 254) << 13 | (uint32_t)(p[3] & 254) << 20;
}
/* A whole stream up to its final 0; -1 when it is not one. */
static int gw_read_stream(const uint8_t *s, size_t n, uint32_t freq, struct gw_rx *r)
{
    struct gw_clock k = { (int32_t)((uint64_t)freq * 512u / 1000000u), 0, 0 };
    uint32_t t = 0;
    size_t i = 0;
    k.cell = k.nominal;
    r->n = -1; r->shift = 0;
    while (i < n && s[i]) {
        uint32_t c = s[i++];
        if (c == 255) {
            if (i + 5 > n) return -1;
            if (s[i] == 2) t += gw_n28(s + i + 1);
            else if (s[i] != 1) return -1;                              /* 1: the index hole went by */
            i += 5;
            continue;
        }
        if (c >= 250) { if (i >= n) return -1; c = 250 + (c - 250) * 255 + s[i++] - 1; }
        gw_change(&k, r, t + c);
        t = 0;
    }
    return i < n ? 0 : -1;
}

/* ---- writing -------------------------------------------------------------- */
struct gw_tx { uint8_t *p, *end; uint32_t cell, gap; int last; };      /* cell: ticks of 2 us, 24.8 */

static void gw_put_change(struct gw_tx *t)
{
    uint32_t v = t->gap >> 8;
    t->gap &= 255u;
    if (t->end - t->p < 3) { t->p = t->end; return; }
    if (v < 250) *t->p++ = (uint8_t)v;
    else {                                                              /* MFM's 8 us are 576 ticks at 72 MHz */
        v -= 250;
        if (v >= 5 * 255) v = 5 * 255 - 1;
        *t->p++ = (uint8_t)(250 + v / 255); *t->p++ = (uint8_t)(1 + v % 255);
    }
}
static void gw_put_raw(struct gw_tx *t, uint32_t w)
{
    for (int i = 31; i >= 0; i--) { t->gap += t->cell; if (w >> i & 1u) gw_put_change(t); }
    t->last = (int)(w & 1u);
}
static uint32_t gw_clocked(uint32_t d, int last)
{
    d &= 0x55555555u;
    uint32_t c = ~(d << 1 | d >> 1) & 0xaaaaaaaau;
    return d | (last ? c & 0x7fffffffu : c);
}
static void gw_put(struct gw_tx *t, uint32_t d) { gw_put_raw(t, gw_clocked(d, t->last)); }
static uint32_t gw_be(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* One track, from the index hole round to it again and a little over (the
   write ends at the hole). Bytes, 0 when it does not fit. */
static size_t gw_write_stream(uint8_t *out, size_t room, uint32_t freq, int track, const uint8_t *data)
{
    struct gw_tx t = { out, out + room, (uint32_t)((uint64_t)freq * 512u / 1000000u), 0, 0 };
    int longs = 0;
    for (; longs < 40; longs++) gw_put(&t, 0);
    for (unsigned s = 0; s < GW_SECTORS; s++) {
        const uint8_t *d = data + s * 512u;
        uint32_t info = 0xff000000u | (uint32_t)track << 16 | s << 8 | (GW_SECTORS - s), c = 0;
        gw_put(&t, 0);
        gw_put_raw(&t, 0x44894489u);
        uint32_t hc = (info >> 1 ^ info) & 0x55555555u;
        gw_put(&t, info >> 1); gw_put(&t, info);
        for (int i = 0; i < 8; i++) gw_put(&t, 0);
        gw_put(&t, hc >> 1); gw_put(&t, hc);
        for (int i = 0; i < 128; i++) { uint32_t v = gw_be(d + 4 * i); c ^= v >> 1 ^ v; }
        c &= 0x55555555u;
        gw_put(&t, c >> 1); gw_put(&t, c);
        for (int i = 0; i < 128; i++) gw_put(&t, gw_be(d + 4 * i) >> 1);
        for (int i = 0; i < 128; i++) gw_put(&t, gw_be(d + 4 * i));
        longs += 272;
    }
    for (; longs < 3500; longs++) gw_put(&t, 0);                        /* 224 ms: a drive 10% slow is covered */
    /* the last time is never written, it only lets the one before it finish */
    t.gap = (uint32_t)((uint64_t)freq / 10000u) << 8; t.cell = 0;
    { uint32_t v = t.gap >> 8;
      if (t.end - t.p < 9) return 0;
      *t.p++ = 255; *t.p++ = 2; v -= 249;
      *t.p++ = (uint8_t)(1u | v << 1); *t.p++ = (uint8_t)(1u | v >> 6); *t.p++ = (uint8_t)(1u | v >> 13); *t.p++ = (uint8_t)(1u | v >> 20);
      *t.p++ = 249; *t.p++ = 0; }
    return (size_t)(t.p - out);
}
#endif
