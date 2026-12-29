/* from AGA-STORM 1.125-1, tools/agaboot/btcrypto.* (GPL-2.0-only); unchanged but for the name */
/* agaboot - matematika Bluetooth pairinga (btcrypto.c): AES-128, AES-CMAC i
 * P-256, za LE legacy pairing i LE Secure Connections. Svi SMP-ovi
 * brojevi ovdje su LSB first, kako idu preko zraka.
 * SPDX-License-Identifier: GPL-2.0-only */
#ifndef AGABOOT_BTCRYPTO_H
#define AGABOOT_BTCRYPTO_H

#include <stdint.h>

void aes128(const uint8_t *key, const uint8_t *in, uint8_t *out);      /* FIPS-197, MSB first */
void smp_e(const uint8_t *k, const uint8_t *pt, uint8_t *out);          /* SMP's e(): LSB first */
void smp_f4(const uint8_t *u, const uint8_t *v, const uint8_t *x, uint8_t z, uint8_t *out);
void smp_f5(const uint8_t *w, const uint8_t *n1, const uint8_t *n2, const uint8_t *a1, const uint8_t *a2,
            uint8_t *mackey, uint8_t *ltk);
void smp_f6(const uint8_t *w, const uint8_t *n1, const uint8_t *n2, const uint8_t *r, const uint8_t *io,
            const uint8_t *a1, const uint8_t *a2, uint8_t *out);
/* P-256: sk 32 bajta, pk 64 (X pa Y), dh 32 (X): 1 gotovo, 0 ključ nije točka na krivulji */
int p256_public(const uint8_t *sk, uint8_t *pk);
int p256_dhkey(const uint8_t *sk, const uint8_t *peer_pk, uint8_t *dh);
int btcrypto_selftest(void);                                            /* AES, CMAC, krivulja: 1 sve u redu */

#endif
