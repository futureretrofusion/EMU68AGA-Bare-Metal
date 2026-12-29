/* SPDX-License-Identifier: GPL-2.0-only
 * The Kickstart ROM: one from the card, or a few to choose from; frf_kick.c. */
#ifndef FRF_KICK_H
#define FRF_KICK_H
#include <stdint.h>
#define FRF_KICKS 8
#define FRF_KICK_ROOM (10u << 20)               /* what mmu.c keeps for them */
#define FRF_STRAP_WORD 0x5CE7u                  /* written to $DFF1F2 when Kickstart is about to choose its boot drive */
struct frf_kick { char name[28]; uint32_t off, size; };
extern struct frf_kick frf_kick[FRF_KICKS];
extern int frf_kicks;                           /* 0: a single ROM, no list */
extern volatile int frf_kick_now, frf_kick_next;/* the one that is in, the one the next reset takes */
extern int frf_kick_hooked;                     /* this ROM reports its strap */
extern uintptr_t frf_kick_phys;
int  frf_kick_parse(const uint8_t *blob, uint32_t size);
int  frf_kick_patch(uint8_t *rom, uint32_t base, uint32_t size, uint8_t *spare, uint32_t spare_base);
void frf_kick_boot(const uint8_t *blob, uint32_t size);
int  frf_kick_reset(void);                      /* the 68k's core, on its way through a reset; 1: another ROM went in */
#endif
