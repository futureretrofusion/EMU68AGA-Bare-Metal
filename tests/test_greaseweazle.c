/* The Greaseweazle driver against a made-up Greaseweazle with a made-up floppy
 * in it: real pulses with jitter and a drive that runs off speed, USB that
 * delivers in pieces, bad sectors, an overrun, a write-protected disk.
 * gcc -std=gnu2x -O2 -I machine/Emu68/src/frf_usb/tinyusb tests/test_greaseweazle.c -o /tmp/gw && /tmp/gw
 * SPDX-License-Identifier: GPL-2.0-only */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#define FRF_GW_TEST
typedef struct { uint8_t daddr; } tuh_itf_info_t;
typedef struct { uint32_t bit_rate; uint8_t s, p, d; } cdc_line_coding_t;
typedef struct tuh_xfer { int x; } tuh_xfer_t;
typedef void (*tuh_xfer_cb_t)(tuh_xfer_t *);
static uint8_t in[2000000], outq[2000000]; static size_t in_r, in_w, out_n; static int stuck, held; static size_t from;
static int coding[4], ncoding;
static int tuh_cdc_itf_get_info(uint8_t i, tuh_itf_info_t *f) { (void)i; f->daddr = 5; return 1; }
static int tuh_vid_pid_get(uint8_t a, uint16_t *v, uint16_t *p) { (void)a; *v = 0x1209; *p = 0x4d69; return 1; }
static uint32_t tuh_cdc_read(uint8_t i, void *b, uint32_t n)
{ (void)i; size_t have = in_w - in_r; if (stuck) { size_t all = in_w - from; if (all && all % 64 == 0) { size_t end = from + all / 4096 * 4096; have = end > in_r ? end - in_r : 0; held++; } } if (n > 900) n = 900; if (n > have) n = (uint32_t)have; memcpy(b, in + in_r, n); in_r += n; return n; }
static uint32_t tuh_cdc_write(uint8_t i, const void *b, uint32_t n) { (void)i; if (n > 3000) n = 3000; memcpy(outq + out_n, b, n); out_n += n; return n; }
static uint32_t tuh_cdc_write_flush(uint8_t i) { (void)i; return 0; }
static int tuh_cdc_read_clear(uint8_t i) { (void)i; in_r = in_w; return 1; }
static int tuh_cdc_set_line_coding(uint8_t i, const cdc_line_coding_t *c, tuh_xfer_cb_t cb, uintptr_t u) { (void)i; (void)u; coding[ncoding++ & 3] = (int)c->bit_rate; cb(0); return 1; }
#include "frf_greaseweazle.c"
void kprintf(const char *f, ...) { (void)f; }
static int finished; void frf_gw_changed(int f) { finished += f; }

/* the device */
#define FREQ 72000000u
static uint32_t *pulse[160]; static int npulse[160];            /* one turn of each track, ticks from the hole */
#define TURN 14400000u
static int cyl, head, motor, sel = -1, bus_ = -1, wprot, nodisk, overrun, zap, zaps, exact, st, writing, seeks;
static double rpm = 1.0;
static void put(const void *p, size_t n) { memcpy(in + in_w, p, n); in_w += n; }
static void put1(int c) { in[in_w++] = (uint8_t)c; }
static void put28(uint32_t v) { put1(1 | (v << 1 & 255)); put1(1 | (v >> 6 & 255)); put1(1 | (v >> 13 & 255)); put1(1 | (v >> 20 & 255)); }
static void flux(uint32_t v) { if (v < 250) put1((int)v); else { uint32_t h = (v - 250) / 255; if (h < 5) { put1((int)(250 + h)); put1((int)(1 + (v - 250) % 255)); } else { put1(255); put1(2); put28(v - 249); put1(249); } } }
static void do_read(int max_index)
{
    int t = cyl * 2 + head, idx = 0; size_t w0 = in_w; st = 0; from = w0;
    if (nodisk || !motor) { put1(0); st = 2; return; }
    uint32_t start = (uint32_t)(rand() % TURN), last = start; double left = 0;
    for (int turn = 0; idx < max_index; turn++) {
        for (int k = 0; k < npulse[t]; k++) {
            uint32_t at = pulse[t][k];
            if (!turn && at < start) continue;
            double d = (double)(at - last) * rpm + left; last = at;
            if (zap && t == 7 && at > 6000000 && at < 6000400) d += 200;
            int v = (int)(d + (rand() % 21 - 10)); left = d - v; if (v < 1) v = 1;       /* 0.28 us of jitter */
            flux((uint32_t)v);
        }
        if (npulse[t] == 0) { put1(255); put1(2); put28(TURN); }
        left += (double)(TURN - last) * rpm; last = 0;
        put1(255); put1(1); put28(0); idx++;
    }
    if (zap && t == 7 && --zaps <= 0) zap = 0;
    if (overrun && !(rand() % 9)) { overrun--; st = 4; in_w -= 5000; }
    if (exact) while ((in_w - w0 + 1) % 64) put1(200);
    put1(0);
}
static size_t used;
static void device(void)
{
    if (in_r == in_w) in_r = in_w = from = 0;
    if (out_n == used) out_n = used = 0;
    while (out_n > used) {
        uint8_t *c = outq + used; size_t n = out_n - used;
        if (writing) {
            uint8_t *z = memchr(c, 0, n); if (!z) { return; }
            uint32_t t = 0, at = 0; int tr = cyl * 2 + head, k = 0; st = 0;
            if (wprot) st = 6; else {
            for (uint8_t *p = c; p < z;) { uint32_t v = *p++;
                if (v == 255) { t += gw_n28(p + 1); p += 5; continue; }
                if (v >= 250) v = 250 + (v - 250) * 255 + *p++ - 1;
                at += t + v; t = 0; if (at >= TURN) break; pulse[tr][k++] = at; }
            if (at < TURN) { printf("write shorter than a turn\n"); exit(1); }
            npulse[tr] = k; }
            put1(0); used += (size_t)(z - c) + 1; writing = 0; continue;
        }
        if (n < 2 || n < c[1]) return;
        int rc = 0; used += c[1];
        switch (c[0]) {
        case 0: { uint8_t i[34] = { 0, 0, 1, 6, 1, 22, 0, 0, 0, 0 }; i[6] = FREQ & 255; i[7] = FREQ >> 8 & 255; i[8] = FREQ >> 16 & 255; i[9] = FREQ >> 24; put(i, 34); continue; }
        case 14: bus_ = c[2]; break;
        case 12: sel = c[2]; break;
        case 13: sel = -1; break;
        case 6: motor = c[3]; if (sel != c[2]) rc = 7; break;
        case 2: if (sel != 1) rc = 3; else cyl = (int8_t)c[2]; seeks++; break;
        case 3: head = c[2]; break;
        case 7: put1(7); put1(0); if (c[1] != 8 || c[2] || c[3] || c[4] || c[5]) exit(3); do_read(c[6]); continue;
        case 8: if (c[2] != 1 || c[3] != 1) exit(4); if (wprot) rc = 6; else writing = 1; break;
        case 9: rc = st; break;
        default: printf("command %d\n", c[0]); exit(2);
        }
        put1(c[0]); put1(rc);
    }
}
static uint32_t now = 1000;
static int run(void) { finished = 0; for (int i = 0; i < 4000000 && !finished; i++) { frf_gw_service(now); device(); if (!(i % 4)) now++; if (out_n == used) out_n = used = 0; } return finished; }
#define CHECK(x) do { if (!(x)) { struct frf_gw_state q; frf_gw_get(&q); printf("FAIL %d: %s  state %d err %d (%s) track %d bad %d\n", __LINE__, #x, q.state, q.error, frf_gw_error_text(q.error), q.track, q.unreadable); return 1; } } while (0)
int main(void)
{
    static uint8_t a[FRF_GW_SIZE], b[FRF_GW_SIZE], w[FRF_GW_SIZE], fl[FRF_GW_BUFFER];
    struct frf_gw_state s;
    srand(5);
    for (unsigned i = 0; i < sizeof a; i++) a[i] = i < 20000 ? 0 : i < 40000 ? 255 : (uint8_t)(rand() >> 7);
    for (int i = 0; i < 160; i++) pulse[i] = calloc(200000, 4);
    CHECK(!frf_gw_start(0, 1, b, fl)); tuh_cdc_mount_cb(0); frf_gw_get(&s); CHECK(s.present && s.state == GW_IDLE);
    /* write it, and read it back */
    memcpy(w, a, sizeof a);
    CHECK(frf_gw_start(1, 1, w, fl)); CHECK(!frf_gw_start(0, 1, b, fl)); CHECK(run()); frf_gw_get(&s);
    CHECK(s.state == GW_WRITE_DONE && !memcmp(a, w, sizeof a) && !motor && sel == -1 && bus_ == 1 && s.minor == 6);
    CHECK(coding[0] == 10000 && coding[1] == 9600);
    CHECK(frf_gw_start(0, 1, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_READ_DONE && !s.unreadable && !memcmp(a, b, sizeof a));
    const double speeds[] = { 0.96, 1.04, 0.93, 1.07 };
    for (int i = 0; i < 4; i++) { rpm = speeds[i]; memset(b, 1, sizeof b); CHECK(frf_gw_start(0, 1, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_READ_DONE && !s.unreadable && !memcmp(a, b, sizeof a)); }
    rpm = 1;
    overrun = 12; memset(b, 1, sizeof b); CHECK(frf_gw_start(0, 1, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_READ_DONE && !memcmp(a, b, sizeof a) && overrun < 12); overrun = 0;
    zap = 1; zaps = 3; memset(b, 1, sizeof b); CHECK(frf_gw_start(0, 1, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_READ_DONE && !s.unreadable && !memcmp(a, b, sizeof a));
    zap = 1; zaps = 99; CHECK(frf_gw_start(0, 1, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_READ_DONE && s.unreadable == 1);
    { int d = 0; for (unsigned i = 0; i < sizeof a; i += 512) d += memcmp(a + i, b + i, 512) != 0; CHECK(d == 1); } zap = 0;
    /* the last transfer full: its end only comes with the next answer */
    exact = stuck = 1; memset(b, 1, sizeof b); CHECK(frf_gw_start(0, 1, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_READ_DONE && !memcmp(a, b, sizeof a) && held > 100); exact = stuck = 0;
    CHECK(frf_gw_start(0, 0, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_FAILED && s.error == 3 && !motor);
    CHECK(frf_gw_start(0, 3, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_READ_DONE && bus_ == 2);
    nodisk = 1; CHECK(frf_gw_start(0, 1, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_FAILED && s.error == 2 && !motor); nodisk = 0;
    wprot = 1; CHECK(frf_gw_start(1, 1, w, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_FAILED && s.error == 6 && !motor); wprot = 0;
    CHECK(frf_gw_start(0, 1, b, fl)); for (int i = 0; i < 3000; i++) { frf_gw_service(now); device(); now++; } frf_gw_cancel(); CHECK(run()); frf_gw_get(&s); CHECK(s.state == GW_FAILED && !strcmp(frf_gw_error_text(s.error), "Stopped") && !motor);
    { int n = npulse[0]; npulse[0] = 0; CHECK(frf_gw_start(0, 1, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_FAILED && s.error == E_NOT_AMIGA); npulse[0] = n; }
    CHECK(frf_gw_start(0, 1, b, fl)); for (int i = 0; i < 3000; i++) { frf_gw_service(now); device(); now++; } tuh_cdc_umount_cb(0); CHECK(run()); frf_gw_get(&s); CHECK(s.state == GW_FAILED && s.error == E_UNPLUGGED && !s.present);
    in_r = in_w = from = out_n = used = 0; writing = 0; tuh_cdc_mount_cb(0); CHECK(frf_gw_start(0, 1, b, fl) && run()); frf_gw_get(&s); CHECK(s.state == GW_READ_DONE && !memcmp(a, b, sizeof a));
    puts("greaseweazle: all checks passed"); return 0;
}
