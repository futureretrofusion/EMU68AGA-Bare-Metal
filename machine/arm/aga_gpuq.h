/* AGA-STORM - u koju od svoje dvije slike GPU smije crtati, i kada (1.128).
 *
 * CRT look na GPUu (aga_v3d.c) crta svaki frame u jednu od dvije slike dok
 * HDMI pokazuje drugu. Adresa nacrtane slike odmah ide u živu display listu,
 * ali HVS je preuzme tek na svom sljedećem frame startu: do tada još skenira
 * prethodnu sliku. Gdje HDMI ne prati Amigu - NTSC na 50 Hz, PAL na 60 Hz,
 * HDMI sync isključen ili još nije zaključan - sljedeći frame često dođe
 * prije tog blanka i bio je nacrtan u sliku na ekranu: tear, kad GPU prestigne
 * scan-out (prijavio RGB2RTG čitajući ovaj kod, EMM #4004).
 *
 * Zato frame čeka, i nacrta se čim HVS prijeđe dalje; noviji frame zauzme
 * njegovo mjesto. Vlastita stranica framea stoji mirno do sljedećeg
 * presentanja, pa je crtanje mora pročitati do tada: prekasno, ostavlja se
 * van. Ništa ovdje ne čeka: aga_hvs.c pita na svakom presentu i u line hooku.
 *
 * Obični C, pa ga host test vozi (host/tests/test_gpuq.c).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef AGA_GPUQ_H
#define AGA_GPUQ_H

#include <stdint.h>

struct gpuq {
    int shown;                /* slika u živoj listi, -1 nijedna */
    int before;               /* ona prije nje, možda još skenirana; -1 nijedna */
    uint32_t at;              /* HVS-ov frame brojač odmah nakon promjene */
    uint64_t t;               /* ... i kada je bila */
    int queued;               /* frame čeka svoje crtanje (2: slika se još skenirala) */
    uint64_t since;           /* ... tada presentan */
    uint32_t waited, dropped; /* frameovi zadržani slikom koja se još skenira; uopće nisu nacrtani */
};

static inline void gpuq_reset(struct gpuq *q)
{
    q->shown = q->before = -1;
    q->queued = 0;
}

/* Je li slika q->before još na ekranu? `count` je HVS-ov frame brojač sada,
   `hold` tickovi koliko nijedan HDMI frame ne traje: brojač koji toliko stoji
   je HVS koji ne pokazuje ništa. */
static inline int gpuq_scanned(struct gpuq *q, uint32_t count, uint64_t now, uint64_t hold)
{
    if (q->before < 0) return 0;
    if (count != q->at || now - q->t > hold) { q->before = -1; return 0; }
    return 1;
}

/* Adresa slike upisana je u živu listu; `count` pročitan POSLIJE upisa:
   frame start između njih onda samo čini da sljedeće crtanje čeka frame koji
   ne bi morao. */
static inline void gpuq_show(struct gpuq *q, int slot, uint32_t count, uint64_t now, uint64_t hold)
{
    if (!gpuq_scanned(q, count, now, hold)) q->before = q->shown;
    q->shown = slot;
    q->at = count;
    q->t = now;
}

/* Slika u koju se sada crta, -1 još nijedna */
static inline int gpuq_target(struct gpuq *q, uint32_t count, uint64_t now, uint64_t hold)
{
    if (gpuq_scanned(q, count, now, hold)) return -1;
    return q->shown == 0 ? 1 : 0;
}

/* Frame presentan: čeka svoje crtanje, umjesto onog koji je još čekao */
static inline void gpuq_present(struct gpuq *q, uint64_t now)
{
    if (q->queued) q->dropped++;
    q->queued = 1;
    q->since = now;
}

/* Čekajući frame se sada može nacrtati: slika u koju se crta, inače -1.
   `room` tickova nakon svog presenta crtanje još smije početi i pročitati
   frame prije nego core opet crta u njegovu stranicu. */
static inline int gpuq_begin(struct gpuq *q, uint32_t count, uint64_t now, uint64_t hold, uint64_t room)
{
    if (!q->queued) return -1;
    if (now - q->since > room) { q->queued = 0; q->dropped++; return -1; }
    int s = gpuq_target(q, count, now, hold);
    if (s < 0) {
        if (q->queued == 1) q->waited++;
        q->queued = 2;                                  /* ubrojeno */
        return -1;
    }
    q->queued = 0;
    return s;
}

#endif
