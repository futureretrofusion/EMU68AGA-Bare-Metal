/* from AGA-STORM 1.125-1, tools/agaboot/btcrypto.* (GPL-2.0-only); with a pause in pmul() */
/* agaboot - matematika Bluetooth pairinga: AES-128 (FIPS-197), AES-CMAC
 * (RFC 4493), NIST P-256 krivulja (FIPS 186) i SMP-ovi e, f4, f5 i f6
 * (Bluetooth Core, Vol 3 Part H 2.2), pisano iz tih dokumenata.
 *
 * SMP piše svoje brojeve LSB first preko zraka; AES i CMAC uzimaju
 * svoje MSB first, pa ih SMP funkcije okrenu na ulazu i izlazu.
 * P-256 brojevi su osam 32-bitnih riječi, najmanje značajna prva, a
 * redukcija polja je FIPS 186 brza za njegov prosti broj. Ništa ovdje
 * ne mora biti constant-time: ključevi žive za jedan pairing.
 *
 * SPDX-License-Identifier: GPL-2.0-only */
#undef _FORTIFY_SOURCE                  /* no __memcpy_chk here */
#include <string.h>
#include "frf_btcrypto.h"

/* ==== AES-128, encrypt only ================================================= */
static const uint8_t sbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16 };

static uint8_t xt(uint8_t x) { return (uint8_t)((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }

void aes128(const uint8_t *key, const uint8_t *in, uint8_t *out)
{
    uint8_t rk[176], st[16], t[16], rcon = 1;
    memcpy(rk, key, 16);
    for (int i = 16; i < 176; i += 4) {
        uint8_t w[4] = { rk[i - 4], rk[i - 3], rk[i - 2], rk[i - 1] };
        if (i % 16 == 0) {
            uint8_t x = w[0];
            w[0] = sbox[w[1]] ^ rcon; w[1] = sbox[w[2]]; w[2] = sbox[w[3]]; w[3] = sbox[x];
            rcon = xt(rcon);
        }
        for (int j = 0; j < 4; j++) rk[i + j] = rk[i - 16 + j] ^ w[j];
    }
    for (int i = 0; i < 16; i++) st[i] = in[i] ^ rk[i];
    for (int r = 1; r <= 10; r++) {
        for (int i = 0; i < 16; i++) t[i] = sbox[st[i]];
        for (int c = 0; c < 4; c++)
            for (int rw = 0; rw < 4; rw++) st[4 * c + rw] = t[4 * ((c + rw) % 4) + rw];
        if (r < 10)
            for (int c = 0; c < 4; c++) {
                uint8_t *m = st + 4 * c, a0 = m[0], a1 = m[1], a2 = m[2], a3 = m[3], x = a0 ^ a1 ^ a2 ^ a3;
                m[0] ^= x ^ xt(a0 ^ a1); m[1] ^= x ^ xt(a1 ^ a2); m[2] ^= x ^ xt(a2 ^ a3); m[3] ^= x ^ xt(a3 ^ a0);
            }
        for (int i = 0; i < 16; i++) st[i] ^= rk[16 * r + i];
    }
    memcpy(out, st, 16);
}

static void flip(uint8_t *o, const uint8_t *in, int n) { for (int i = 0; i < n; i++) o[i] = in[n - 1 - i]; }

void smp_e(const uint8_t *k, const uint8_t *pt, uint8_t *out)
{
    uint8_t kk[16], pp[16], oo[16];
    flip(kk, k, 16); flip(pp, pt, 16);
    aes128(kk, pp, oo);
    flip(out, oo, 16);
}

/* ==== AES-CMAC (RFC 4493), MSB first ======================================== */
static void subkey(uint8_t *k)                         /* k <<= 1, ^ 0x87 kad bit ispadne */
{
    int msb = k[0] & 0x80;
    for (int i = 0; i < 15; i++) k[i] = (uint8_t)((k[i] << 1) | (k[i + 1] >> 7));
    k[15] = (uint8_t)(k[15] << 1);
    if (msb) k[15] ^= 0x87;
}

static void cmac(const uint8_t *key, const uint8_t *m, int len, uint8_t *out)
{
    uint8_t k1[16], x[16], last[16];
    memset(x, 0, 16);
    aes128(key, x, k1);
    subkey(k1);                                        /* K1 */
    int n = (len + 15) / 16, whole = n > 0 && len % 16 == 0;
    if (!n) n = 1;
    if (whole) memcpy(last, m + 16 * (n - 1), 16);
    else {
        int r = len - 16 * (n - 1);
        memset(last, 0, 16);
        memcpy(last, m + 16 * (n - 1), r);
        last[r] = 0x80;
        subkey(k1);                                    /* K2 */
    }
    for (int i = 0; i < 16; i++) last[i] ^= k1[i];
    for (int b = 0; b < n - 1; b++) {
        for (int i = 0; i < 16; i++) x[i] ^= m[16 * b + i];
        aes128(key, x, x);
    }
    for (int i = 0; i < 16; i++) x[i] ^= last[i];
    aes128(key, x, out);
}

/* SMP's AES-CMAC: key, message and result LSB first */
static void cmac_lsb(const uint8_t *k, const uint8_t *m, int len, uint8_t *out)
{
    uint8_t kk[16], mm[80], oo[16];
    flip(kk, k, 16); flip(mm, m, len);
    cmac(kk, mm, len, oo);
    flip(out, oo, 16);
}

/* f4(U, V, X, Z) = AES-CMAC_X(U || V || Z) */
void smp_f4(const uint8_t *u, const uint8_t *v, const uint8_t *x, uint8_t z, uint8_t *out)
{
    uint8_t m[65];
    m[0] = z;
    memcpy(m + 1, v, 32);
    memcpy(m + 33, u, 32);
    cmac_lsb(x, m, 65, out);
}

/* f5(W, N1, N2, A1, A2): T = AES-CMAC_SALT(W), pa
   AES-CMAC_T(Counter || "btle" || N1 || N2 || A1 || A2 || 256) za 0 (MacKey) i 1 (LTK) */
void smp_f5(const uint8_t *w, const uint8_t *n1, const uint8_t *n2, const uint8_t *a1, const uint8_t *a2,
            uint8_t *mackey, uint8_t *ltk)
{
    static const uint8_t salt[16] = { 0xbe, 0x83, 0x60, 0x5a, 0xdb, 0x0b, 0x37, 0x60,
                                      0x38, 0xa5, 0xf5, 0xaa, 0x91, 0x83, 0x88, 0x6c };
    uint8_t t[16], m[53];
    cmac_lsb(salt, w, 32, t);
    m[0] = 0x00; m[1] = 0x01;                          /* Length 256 */
    memcpy(m + 2, a2, 7);
    memcpy(m + 9, a1, 7);
    memcpy(m + 16, n2, 16);
    memcpy(m + 32, n1, 16);
    m[48] = 0x65; m[49] = 0x6c; m[50] = 0x74; m[51] = 0x62;   /* "btle" */
    m[52] = 0;
    cmac_lsb(t, m, 53, mackey);
    m[52] = 1;
    cmac_lsb(t, m, 53, ltk);
}

/* f6(W, N1, N2, R, IOcap, A1, A2) = AES-CMAC_W(N1 || N2 || R || IOcap || A1 || A2) */
void smp_f6(const uint8_t *w, const uint8_t *n1, const uint8_t *n2, const uint8_t *r, const uint8_t *io,
            const uint8_t *a1, const uint8_t *a2, uint8_t *out)
{
    uint8_t m[65];
    memcpy(m, a2, 7);
    memcpy(m + 7, a1, 7);
    memcpy(m + 14, io, 3);
    memcpy(m + 17, r, 16);
    memcpy(m + 33, n2, 16);
    memcpy(m + 49, n1, 16);
    cmac_lsb(w, m, 65, out);
}

/* ==== P-256 ================================================================= */
typedef uint32_t fe[8];
static const fe P = { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0, 0, 1, 0xFFFFFFFF };
static const fe B = { 0x27D2604B, 0x3BCE3C3E, 0xCC53B0F6, 0x651D06B0, 0x769886BC, 0xB3EBBD55, 0xAA3A93E7, 0x5AC635D8 };
static const fe GX = { 0xD898C296, 0xF4A13945, 0x2DEB33A0, 0x77037D81, 0x63A440F2, 0xF8BCE6E5, 0xE12C4247, 0x6B17D1F2 };
static const fe GY = { 0x37BF51F5, 0xCBB64068, 0x6B315ECE, 0x2BCE3357, 0x7C0F9E16, 0x8EE7EB4A, 0xFE1A7F9B, 0x4FE342E2 };
static const fe N = { 0xFC632551, 0xF3B9CAC2, 0xA7179E84, 0xBCE6FAAD, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0xFFFFFFFF };

static int fcmp(const uint32_t *a, const uint32_t *b)
{
    for (int i = 7; i >= 0; i--) if (a[i] != b[i]) return a[i] > b[i] ? 1 : -1;
    return 0;
}
static int fzero(const uint32_t *a) { for (int i = 0; i < 8; i++) if (a[i]) return 0; return 1; }

static uint32_t addc(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    uint64_t c = 0;
    for (int i = 0; i < 8; i++) { c += (uint64_t)a[i] + b[i]; r[i] = (uint32_t)c; c >>= 32; }
    return (uint32_t)c;
}
static uint32_t subb(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    int64_t t = 0;
    for (int i = 0; i < 8; i++) { t += (int64_t)a[i] - b[i]; r[i] = (uint32_t)t; t = t < 0 ? -1 : 0; }
    return t ? 1 : 0;
}

static void fadd(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    if (addc(r, a, b) || fcmp(r, P) >= 0) subb(r, r, P);
}
static void fsub(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    if (subb(r, a, b)) addc(r, r, P);
}

/* a 512-bit product (16 words) mod p: FIPS 186's s1 + 2s2 + 2s3 + s4 + s5 - d1 - d2 - d3 - d4 */
static void fred(uint32_t *r, const uint32_t *c)
{
    int64_t a[8];
    a[0] = (int64_t)c[0] + c[8] + c[9] - c[11] - c[12] - c[13] - c[14];
    a[1] = (int64_t)c[1] + c[9] + c[10] - c[12] - c[13] - c[14] - c[15];
    a[2] = (int64_t)c[2] + c[10] + c[11] - c[13] - c[14] - c[15];
    a[3] = (int64_t)c[3] + 2 * (int64_t)c[11] + 2 * (int64_t)c[12] + c[13] - c[15] - c[8] - c[9];
    a[4] = (int64_t)c[4] + 2 * (int64_t)c[12] + 2 * (int64_t)c[13] + c[14] - c[9] - c[10];
    a[5] = (int64_t)c[5] + 2 * (int64_t)c[13] + 2 * (int64_t)c[14] + c[15] - c[10] - c[11];
    a[6] = (int64_t)c[6] + 2 * (int64_t)c[14] + 2 * (int64_t)c[15] + c[14] + c[13] - c[8] - c[9];
    a[7] = (int64_t)c[7] + 2 * (int64_t)c[15] + c[15] + c[8] - c[10] - c[11] - c[12] - c[13];
    int64_t carry = 0;
    for (int i = 0; i < 8; i++) {
        int64_t v = a[i] + carry;
        r[i] = (uint32_t)v;
        carry = (v - (int64_t)(uint32_t)v) / 4294967296LL;   /* točno: v - njegova niska riječ je višekratnik 2^32 */
    }
    /* r + carry * 2^256: p se oduzme ili doda dok ne uđe u [0, p) */
    while (carry > 0) carry -= subb(r, r, P);
    while (carry < 0) carry += addc(r, r, P);
    while (fcmp(r, P) >= 0) subb(r, r, P);
}

static void fmul(uint32_t *r, const uint32_t *a, const uint32_t *b)
{
    uint32_t c[16];
    memset(c, 0, sizeof c);
    for (int i = 0; i < 8; i++) {
        uint64_t carry = 0;
        for (int j = 0; j < 8; j++) {
            uint64_t t = (uint64_t)a[i] * b[j] + c[i + j] + carry;
            c[i + j] = (uint32_t)t;
            carry = t >> 32;
        }
        c[i + 8] = (uint32_t)carry;
    }
    fred(r, c);
}

static void finv(uint32_t *r, const uint32_t *a)        /* a^(p-2) */
{
    fe e, x;
    uint32_t two[8] = { 2, 0, 0, 0, 0, 0, 0, 0 };
    subb(e, P, two);
    memcpy(x, a, sizeof x);
    fe acc = { 1, 0, 0, 0, 0, 0, 0, 0 };
    for (int bit = 255; bit >= 0; bit--) {
        fmul(acc, acc, acc);
        if ((e[bit >> 5] >> (bit & 31)) & 1) fmul(acc, acc, x);
    }
    memcpy(r, acc, sizeof acc);
}

struct jp { fe x, y, z; int inf; };

static void pdbl(struct jp *r, const struct jp *p)       /* a = -3: dbl-2001-b */
{
    fe delta, gamma, beta, alpha, t1, t2, t3;
    if (p->inf || fzero(p->y)) { r->inf = 1; return; }
    fmul(delta, p->z, p->z);
    fmul(gamma, p->y, p->y);
    fmul(beta, p->x, gamma);
    fsub(t1, p->x, delta);
    fadd(t2, p->x, delta);
    fmul(t3, t1, t2);
    fadd(alpha, t3, t3); fadd(alpha, alpha, t3);       /* 3 (X - delta)(X + delta) */
    fadd(t1, p->y, p->z);
    fmul(t1, t1, t1);
    fsub(t1, t1, gamma);
    fsub(r->z, t1, delta);                             /* Z3 = (Y + Z)^2 - gamma - delta */
    fadd(t2, beta, beta); fadd(t2, t2, t2);            /* 4 beta */
    fadd(t3, t2, t2);                                  /* 8 beta */
    fmul(t1, alpha, alpha);
    fsub(r->x, t1, t3);                                /* X3 = alpha^2 - 8 beta */
    fsub(t2, t2, r->x);
    fmul(t2, alpha, t2);
    fmul(t3, gamma, gamma);
    fadd(t3, t3, t3); fadd(t3, t3, t3); fadd(t3, t3, t3);   /* 8 gamma^2 */
    fsub(r->y, t2, t3);                                /* Y3 = alpha (4 beta - X3) - 8 gamma^2 */
    r->inf = 0;
}

static void padd(struct jp *r, const struct jp *p, const uint32_t *qx, const uint32_t *qy)   /* + an affine Q */
{
    fe z1z1, u2, s2, h, rr, hh, hhh, v, t;
    if (p->inf) {
        memcpy(r->x, qx, 32); memcpy(r->y, qy, 32);
        memset(r->z, 0, 32); r->z[0] = 1; r->inf = 0;
        return;
    }
    fmul(z1z1, p->z, p->z);
    fmul(u2, qx, z1z1);
    fmul(s2, qy, p->z); fmul(s2, s2, z1z1);
    fsub(h, u2, p->x);
    fsub(rr, s2, p->y);
    if (fzero(h)) {
        if (fzero(rr)) { struct jp c = *p; pdbl(r, &c); }
        else r->inf = 1;
        return;
    }
    fmul(hh, h, h);
    fmul(hhh, h, hh);
    fmul(v, p->x, hh);
    struct jp o;
    fmul(t, rr, rr); fsub(t, t, hhh); fsub(t, t, v); fsub(o.x, t, v);   /* X3 = r^2 - HHH - 2V */
    fsub(t, v, o.x); fmul(t, rr, t);
    fmul(u2, p->y, hhh); fsub(o.y, t, u2);             /* Y3 = r (V - X3) - Y1 HHH */
    fmul(o.z, p->z, h);
    o.inf = 0;
    *r = o;
}

static int on_curve(const uint32_t *x, const uint32_t *y)   /* y^2 = x^3 - 3x + b, oba ispod p */
{
    fe l, r, t;
    if (fcmp(x, P) >= 0 || fcmp(y, P) >= 0) return 0;
    fmul(l, y, y);
    fmul(t, x, x); fmul(r, t, x);
    fsub(r, r, x); fsub(r, r, x); fsub(r, r, x);
    fadd(r, r, B);
    return fcmp(l, r) == 0;
}

/* k Q u affine (ox, oy): 0 kad je točka u beskonačnosti */
static int pmul(const uint32_t *k, const uint32_t *qx, const uint32_t *qy, uint32_t *ox, uint32_t *oy)
{
    struct jp a;
    a.inf = 1;
    for (int bit = 255; bit >= 0; bit--) {
        extern void frf_bt_breathe(void);
        struct jp t = a;
        if (!(bit & 3)) frf_bt_breathe();
        pdbl(&a, &t);
        if ((k[bit >> 5] >> (bit & 31)) & 1) { t = a; padd(&a, &t, qx, qy); }
    }
    if (a.inf) return 0;
    fe zi, z2;
    finv(zi, a.z);
    fmul(z2, zi, zi);
    fmul(ox, a.x, z2);
    fmul(z2, z2, zi);
    fmul(oy, a.y, z2);
    return 1;
}

static void from_lsb(uint32_t *w, const uint8_t *b)
{
    for (int i = 0; i < 8; i++)
        w[i] = (uint32_t)b[4 * i] | (uint32_t)b[4 * i + 1] << 8 | (uint32_t)b[4 * i + 2] << 16 | (uint32_t)b[4 * i + 3] << 24;
}
static void to_lsb(uint8_t *b, const uint32_t *w)
{
    for (int i = 0; i < 8; i++) {
        b[4 * i] = (uint8_t)w[i]; b[4 * i + 1] = (uint8_t)(w[i] >> 8);
        b[4 * i + 2] = (uint8_t)(w[i] >> 16); b[4 * i + 3] = (uint8_t)(w[i] >> 24);
    }
}

int p256_public(const uint8_t *sk, uint8_t *pk)
{
    fe k, x, y;
    from_lsb(k, sk);
    if (fzero(k) || fcmp(k, N) >= 0 || !pmul(k, GX, GY, x, y)) return 0;
    to_lsb(pk, x); to_lsb(pk + 32, y);
    return 1;
}

int p256_dhkey(const uint8_t *sk, const uint8_t *peer_pk, uint8_t *dh)
{
    fe k, px, py, x, y;
    from_lsb(k, sk);
    from_lsb(px, peer_pk); from_lsb(py, peer_pk + 32);
    if (!on_curve(px, py) || !pmul(k, px, py, x, y)) return 0;   /* nijedna naša točka: odbijeno */
    to_lsb(dh, x);
    return 1;
}

/* ==== self-test ============================================================== */
int btcrypto_selftest(void)
{
    static const uint8_t k[16] = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
    static const uint8_t pt[16] = { 0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff };
    static const uint8_t ct[16] = { 0x69,0xc4,0xe0,0xd8,0x6a,0x7b,0x04,0x30,0xd8,0xcd,0xb7,0x80,0x70,0xb4,0xc5,0x5a };
    /* RFC 4493's examples 1 and 2 */
    static const uint8_t ck[16] = { 0x2b,0x7e,0x15,0x16,0x28,0xae,0xd2,0xa6,0xab,0xf7,0x15,0x88,0x09,0xcf,0x4f,0x3c };
    static const uint8_t m16[16] = { 0x6b,0xc1,0xbe,0xe2,0x2e,0x40,0x9f,0x96,0xe9,0x3d,0x7e,0x11,0x73,0x93,0x17,0x2a };
    static const uint8_t t0[16] = { 0xbb,0x1d,0x69,0x29,0xe9,0x59,0x37,0x28,0x7f,0xa3,0x7d,0x12,0x9b,0x75,0x67,0x46 };
    static const uint8_t t16[16] = { 0x07,0x0a,0x16,0xb4,0x6b,0x4d,0x41,0x44,0xf7,0x9b,0xdd,0x9d,0xd0,0x4a,0x28,0x7c };
    uint8_t o[16];
    aes128(k, pt, o);
    if (memcmp(o, ct, 16)) return 0;
    cmac(ck, m16, 0, o);
    if (memcmp(o, t0, 16)) return 0;
    cmac(ck, m16, 16, o);
    if (memcmp(o, t16, 16)) return 0;
    if (!on_curve(GX, GY)) return 0;
    return 1;
}
