/* AGA-STORM - tablice CRT maski za GPU (1.128, aga_v3d.c).
 *
 * RGB2RTG 0.93 (kernel/rgb_v3d.h, docs/V3D-SHADERS.md, Astair86, 2026;
 * EMM #4003): što svaki HDMI pixel slike zadrži od svake boje. Maskini
 * redovi su najviše tri vrste, pa za svaku postoji tablica stupaca i za
 * svaki red adresa njegove vlastite. Perioda je grilleova - tri stupca, šest
 * na displayu višem od 1440 redaka (w = 1 ili 2) - brojena od kuta slike,
 * kao grille u aga_hvs.c, koji se vidi gdje GPU ne crta.
 *   Grille   svaki treći stupac taman
 *   Slot     to, i u svakom slotu od 4 w redaka taman most, neparni
 *            stupci slotova pola slota niže
 *   Stripes  crvena, zelena, plava, po w stupaca: pruga zadrži svoju boju
 *            cijelu, druge dvije ono što jakost ostavi
 *   Slots    pruge s mostovima slot maske
 *   Dots     pruge dvostruko šire, svakih 2 w redaka pola trijade dalje
 *
 * Obični C, pa ga host test čita (host/tests/test_mask.c).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef AGA_MASK_H
#define AGA_MASK_H

#include <stdint.h>

enum { MASK_NONE, MASK_GRILLE, MASK_SLOT, MASK_STRIPES, MASK_SLOTS, MASK_DOTS, MASK_TYPES };

/* Keep brightness: faktori, od 256, vlastite boje stupca i onoga što ga tamni
   (bez toga 256 i što jakost ostavi), i linija koja ih vrati gore gdje je
   vlastita boja već na 255: pixel je barem w - (255 - on) k / 32 */
struct mask_keep { uint32_t own, dim, k, w; };

/* x^y za x 0..4, na šest znamenki: kernel nema libm */
static inline float mask_pow(float x, float y)
{
    if (x <= 0.0f) return 0.0f;
    union { float f; uint32_t u; } c = { .f = x };
    int e = (int)(c.u >> 23) - 127;
    c.u = (c.u & 0x7fffff) | 127u << 23;                /* 1..2 */
    if (c.f > 1.41421356f) { c.f *= 0.5f; e++; }
    float z = (c.f - 1.0f) / (c.f + 1.0f), q = z * z;
    float l = ((float)e + z * (2.88539008f + q * (0.96179669f + q * (0.57707802f + q * 0.41219858f)))) * y;   /* log2 */
    if (l < -30.0f) return 0.0f;
    int n = (int)(l + (l < 0.0f ? -0.5f : 0.5f));
    float r = (l - (float)n) * 0.69314718f;
    c.u = (uint32_t)(n + 127) << 23;
    return c.f * (1.0f + r * (1.0f + r * (0.5f + r * (0.16666667f + r * (0.041666667f + r * 0.0083333333f)))));
}

/* Oko uzima svjetlo stupaca skupa, a svjetlo ide s vrijednošću pixela na
   2.2: dio slike ostaje cijeli (po tipu), ostatak na onome što jakost ostavi.
   Gain koji vraća svjetlo, do gdje je vlastita boja puna; odande do bijelog
   linija, položena da i na pola puta svjetlo bude točno. */
static inline void mask_keep_calc(uint32_t type, uint32_t pct, uint32_t keep, struct mask_keep *o)
{
    static const float share[MASK_TYPES] = { 1.0f, 2.0f / 3, 0.5f, 1.0f / 3, 0.25f, 1.0f / 3 };
    float d = 1.0f - (float)pct / 100.0f, c = (float)keep / 100.0f, s = share[type < MASK_TYPES ? type : 0];
    o->own = 256;
    o->dim = 256 - (pct * 256 + 50) / 100;
    o->k = o->w = 0;
    if (!keep || !pct || !type || type >= MASK_TYPES) return;
    float y = s + (1.0f - s) * mask_pow(d, 2.2f);
    float go = 1.0f + (mask_pow(y, -1.0f / 2.2f) - 1.0f) * c, w = d + (1.0f - d) * c;
    float p0 = 1.0f / go, pm = 0.5f * (p0 + 1.0f);
    float at = 0.5f * (y * mask_pow(go, 2.2f) + s + (1.0f - s) * mask_pow(w, 2.2f));   /* svjetlo zadržano, ispod toga i na bijelom */
    float t = mask_pow((at * mask_pow(pm, 2.2f) - s) / (1.0f - s), 1.0f / 2.2f);
    float k = (w - t) / (1.0f - pm), k1 = (w - d) / (1.0f - p0);
    if (k > k1) k = k1;                                 /* kroz točku gdje je vlastita boja puna */
    if (k < 0.5f * k1) k = 0.5f * k1;
    o->own = (uint32_t)(go * 256.0f + 0.5f);
    o->dim = (uint32_t)(go * d * 256.0f + 0.5f);
    o->k = (uint32_t)(k * 32.0f + 0.5f);
    o->w = (uint32_t)(255.0f * w + 0.5f);
    if (o->own > 511) o->own = 511;                     /* devet bitova tablice */
    if (o->k > 257) o->k = 257;                         /* 255 toga u 16 bitova (keep_pixel) */
}

/* Tri faktora stupca u jednoj riječi. GPU množi bitove pixela 0-7 s bitovima
   0-8, 8-15 s 9-17, 16-23 s 18-26, a moji su pixeli R G B odozdo
   (tools/v3d/mkcrt.py; RGB2RTG B G R). */
static inline uint32_t mask_f3(uint32_t r, uint32_t g, uint32_t b) { return r | g << 9 | b << 18; }

/* Riječ stupca x u retku svake vrste */
static inline void mask_column(uint32_t type, uint32_t own, uint32_t dim, uint32_t w, uint32_t x, uint32_t f[3])
{
    uint32_t p = 3 * w, all = mask_f3(dim, dim, dim);
    if (type == MASK_DOTS) {
        for (uint32_t k = 0; k < 2; k++) {
            uint32_t c = (x + k * p) % (2 * p) / (2 * w);
            f[k] = mask_f3(c == 0 ? own : dim, c == 1 ? own : dim, c == 2 ? own : dim);
        }
        f[2] = f[0];
        return;
    }
    uint32_t c = x % p / w, odd = (x / p) & 1;
    f[0] = type <= MASK_SLOT ? (c == 2 ? all : mask_f3(own, own, own))
                             : mask_f3(c == 0 ? own : dim, c == 1 ? own : dim, c == 2 ? own : dim);
    f[1] = odd ? f[0] : all;                            /* most parnih stupaca */
    f[2] = odd ? all : f[0];                            /* ... onaj neparnih */
}

/* Koje je vrste red y */
static inline uint32_t mask_row(uint32_t type, uint32_t w, uint32_t y)
{
    uint32_t rows = 4 * w, r = y % rows;                /* slot */
    if (type == MASK_DOTS) return y / (2 * w) & 1;
    if (type != MASK_SLOT && type != MASK_SLOTS) return 0;
    return r >= rows - w ? 1 : (r + rows / 2) % rows >= rows - w ? 2 : 0;
}

#endif
