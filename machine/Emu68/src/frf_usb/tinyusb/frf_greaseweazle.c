/* SPDX-License-Identifier: GPL-2.0-only
 *
 * Greaseweazle over USB CDC, on the USB core's loop: nothing here waits. Each
 * operation is written top to bottom and picks up where it left off (GW_WAIT).
 * The protocol is from the Greaseweazle host tools by Keir Fraser, which are in
 * the public domain (github.com/keirf/greaseweazle, usb.py).
 */
#ifndef FRF_GW_TEST
#include "tusb.h"
#include "class/cdc/cdc_host.h"
#endif
#include "frf_greaseweazle.h"
#include "frf_gw_flux.h"
#include <string.h>
extern void kprintf(const char *format, ...);

enum { C_GETINFO = 0, C_SEEK = 2, C_HEAD = 3, C_MOTOR = 6, C_READ = 7, C_WRITE = 8, C_STATUS = 9,
       C_SELECT = 12, C_DESELECT = 13, C_BUS = 14 };
/* 1-13 are the device's own */
enum { E_TIMEOUT = 32, E_UNPLUGGED, E_GARBAGE, E_NOT_AMIGA, E_VERIFY, E_FIRMWARE, E_CANCELLED, E_TOO_MUCH };

static struct {
    uint8_t mounted, idx, addr;
    volatile uint8_t ask;                           /* 1 read, 2 write; the 68k core sets it, last */
    volatile uint8_t cancel;
    uint8_t ask_unit, ask_write;
    uint8_t *image, *flux;
    volatile uint8_t state, error, major, minor;
    volatile int16_t track;
    volatile uint16_t unreadable;
    /* the running operation */
    int line;
    uint8_t cmd[8], reply[34], want, got, rc, fail, tries, coded;
    uint32_t since, freq, have, keep;
    size_t len, at;
    struct gw_rx rx;
    uint8_t check[GW_TRACK];
} gw;

const char *frf_gw_error_text(int e)
{
    switch (e) {
    case 2:  return "No disk in the drive";
    case 3:  return "No drive, or not this one";
    case 4: case 5: return "USB was too slow";
    case 6:  return "The disk is write-protected";
    case 7: case 8: case 9: return "No drive with that name";
    case 11: return "The drive cannot reach that track";
    case E_TIMEOUT:   return "No answer";
    case E_UNPLUGGED: return "Unplugged";
    case E_NOT_AMIGA: return "Not an AmigaDOS disk";
    case E_VERIFY:    return "Written, but does not read back";
    case E_FIRMWARE:  return "Its firmware needs an update";
    case E_CANCELLED: return "Stopped";
    default: return "It reported an error";
    }
}
void frf_gw_get(struct frf_gw_state *s)
{
    s->present = gw.mounted; s->state = gw.state; s->error = gw.error; s->unit = gw.ask_unit;
    s->major = gw.major; s->minor = gw.minor; s->track = gw.track; s->unreadable = gw.unreadable;
}
int frf_gw_start(int write, int unit, uint8_t *image, uint8_t *flux)
{
    if (!gw.mounted || gw.ask || gw.state == GW_READING || gw.state == GW_WRITING || !image || !flux) return 0;
    gw.image = image; gw.flux = flux;
    gw.ask_unit = (uint8_t)unit; gw.ask_write = (uint8_t)!!write;
    gw.track = 0; gw.unreadable = 0; gw.cancel = 0;
    gw.state = write ? GW_WRITING : GW_READING;
    __atomic_store_n(&gw.ask, (uint8_t)1, __ATOMIC_RELEASE);
    return 1;
}
void frf_gw_cancel(void) { gw.cancel = 1; }

/* ---- TinyUSB ---------------------------------------------------------------- */
void tuh_cdc_mount_cb(uint8_t idx)
{
    tuh_itf_info_t info;
    uint16_t vid = 0, pid = 0;
    if (!tuh_cdc_itf_get_info(idx, &info) || !tuh_vid_pid_get(info.daddr, &vid, &pid)) return;
    if (gw.mounted || vid != 0x1209 || (pid != 0x4d69 && pid != 0x0001)) return;    /* 0001: the first ones */
    gw.idx = idx; gw.addr = info.daddr; gw.major = gw.minor = 0;
    gw.mounted = 1;
    kprintf("[GW] Greaseweazle at address %u\n", info.daddr);
    frf_gw_changed(0);
}
void tuh_cdc_umount_cb(uint8_t idx)
{
    if (!gw.mounted || gw.idx != idx) return;
    gw.mounted = 0;
    kprintf("[GW] unplugged\n");
    frf_gw_changed(0);
}

/* ---- one command: what goes out, then two bytes back and maybe more --------- */
static uint32_t gw_now;
static int late(uint32_t ms) { return gw_now - gw.since >= ms; }
static void coded_cb(tuh_xfer_t *x) { (void)x; gw.coded = 1; }

static void send(const uint8_t *c, int n, int more)
{
    memcpy(gw.cmd, c, (size_t)n);
    gw.want = (uint8_t)(2 + more); gw.got = 0; gw.rc = 0;
    gw.since = gw_now;
    tuh_cdc_write(gw.idx, gw.cmd, (uint32_t)n);
    tuh_cdc_write_flush(gw.idx);
}
/* 1 when the answer is there, with what it said in rc */
static int answered(void)
{
    uint8_t want = gw.got >= 2 && gw.reply[1] ? 2 : gw.want;
    if (gw.got < want) {
        uint32_t lim = gw.got < 2 ? 2u : want;
        gw.got = (uint8_t)(gw.got + tuh_cdc_read(gw.idx, gw.reply + gw.got, lim - gw.got));
        if (gw.got >= 2 && gw.reply[1]) want = 2;
        if (gw.got < want) {
            if (!late(8000)) return 0;
            gw.rc = E_TIMEOUT;
            return 1;
        }
    }
    gw.rc = gw.reply[0] != gw.cmd[0] ? E_GARBAGE : gw.reply[1];
    return 1;
}

#define GW_WAIT(c)      do { gw.line = __LINE__; __attribute__((fallthrough)); case __LINE__: if (!(c)) return; } while (0)
#define CMD_MORE(m, ...) do { const uint8_t c_[] = { __VA_ARGS__ }; send(c_, (int)sizeof c_, m); \
                             GW_WAIT(answered()); } while (0)
#define CMD(...)        CMD_MORE(0, __VA_ARGS__)
#define FAIL(e)         do { gw.fail = (uint8_t)(e); goto out; } while (0)
#define MUST(...)       do { CMD(__VA_ARGS__); if (gw.rc) FAIL(gw.rc); } while (0)

/* a stream comes in until its final 0; 1 = no more is coming */
static int flux_in(void)
{
    uint32_t room = FRF_GW_BUFFER - (uint32_t)gw.len, n;
    if (!room) return 1;
    n = tuh_cdc_read(gw.idx, gw.flux + gw.len, room);
    if (n) { gw.len += n; gw.since = gw_now; }
    if (gw.len && gw.flux[gw.len - 1] == 0) return 1;
    return late(gw.len ? 400 : 4000);
}
/* A last packet that is exactly full ends nothing for USB, and what is in that
   transfer stays behind: the answer to the next question pushes it out, and
   comes at its end. */
static int flux_tail(void)
{
    gw.len += tuh_cdc_read(gw.idx, gw.flux + gw.len, FRF_GW_BUFFER - (uint32_t)gw.len);
    if (gw.len >= 3 && gw.flux[gw.len - 3] == 0 && gw.flux[gw.len - 2] == C_STATUS) return gw.rc = 1;
    return late(8000);
}
static int flux_out(void)
{
    if (gw.at < gw.len) {
        uint32_t n = tuh_cdc_write(gw.idx, gw.flux + gw.at, (uint32_t)(gw.len - gw.at));
        if (n) { gw.at += n; gw.since = gw_now; }
        tuh_cdc_write_flush(gw.idx);
    }
    return gw.at == gw.len || late(4000);
}
static uint32_t flux_decode(uint8_t *out, uint32_t have)
{
    memset(&gw.rx, 0, sizeof gw.rx);
    gw.rx.track = gw.track; gw.rx.out = out; gw.rx.have = have;
    (void)gw_read_stream(gw.flux, gw.len, gw.freq, &gw.rx);
    return gw.rx.have;
}
static uint8_t bus(void)  { return gw.ask_unit < 2 ? 1 : 2; }            /* A, B on a PC cable; DS0-2 on a straight one */
static uint8_t unit(void) { return (uint8_t)(gw.ask_unit < 2 ? gw.ask_unit : gw.ask_unit - 2); }

static void gw_run(void)
{
    static const cdc_line_coding_t clear = { 10000, 0, 0, 8 }, normal = { 9600, 0, 0, 8 };
    switch (gw.line) {
    case 0:
        if (!__atomic_load_n(&gw.ask, __ATOMIC_ACQUIRE)) return;
        gw.fail = 0;
        /* "baud rate" 10000 clears whatever it was in the middle of */
        gw.coded = 0; gw.since = gw_now;
        if (tuh_cdc_set_line_coding(gw.idx, &clear, coded_cb, 0)) GW_WAIT(gw.coded || late(1000));
        gw.coded = 0; gw.since = gw_now;
        if (tuh_cdc_set_line_coding(gw.idx, &normal, coded_cb, 0)) GW_WAIT(gw.coded || late(1000));
        gw.since = gw_now;
        GW_WAIT(late(20));
        tuh_cdc_read_clear(gw.idx);

        CMD_MORE(32, C_GETINFO, 3, 0);
        if (gw.rc) FAIL(gw.rc);
        gw.major = gw.reply[2]; gw.minor = gw.reply[3];
        gw.freq = (uint32_t)gw.reply[6] | (uint32_t)gw.reply[7] << 8 | (uint32_t)gw.reply[8] << 16 | (uint32_t)gw.reply[9] << 24;
        if (!gw.reply[4]) FAIL(E_FIRMWARE);                              /* in its update mode */
        if (gw.freq < 10000000u || gw.freq > 200000000u) FAIL(E_FIRMWARE);
        MUST(C_BUS, 3, bus());
        MUST(C_SELECT, 3, unit());
        MUST(C_MOTOR, 4, unit(), 1);
        MUST(C_SEEK, 3, 0);

        for (gw.track = 0; gw.track < FRF_GW_TRACKS; gw.track++) {
            frf_gw_changed(0);
            if (gw.cancel) FAIL(E_CANCELLED);
            MUST(C_SEEK, 3, (uint8_t)(gw.track / 2));
            MUST(C_HEAD, 3, (uint8_t)(gw.track & 1));
            gw.have = gw.keep = 0;
            for (gw.tries = 0; gw.tries < 8 && gw.have != GW_ALL; gw.tries++) {
                if (gw.cancel) FAIL(E_CANCELLED);
                if (gw.ask_write) {
                    gw.len = gw_write_stream(gw.flux, FRF_GW_BUFFER, gw.freq, gw.track, gw.image + (uint32_t)gw.track * GW_TRACK);
                    gw.at = 0;
                    MUST(C_WRITE, 4, 1, 1);                              /* from the index hole to the index hole */
                    gw.since = gw_now;
                    GW_WAIT(flux_out());
                    if (gw.at < gw.len) FAIL(E_TIMEOUT);
                    gw.since = gw_now; gw.got = 0;
                    GW_WAIT((gw.got = (uint8_t)(gw.got + tuh_cdc_read(gw.idx, gw.reply, 1u))) != 0 || late(4000));
                    if (!gw.got) FAIL(E_TIMEOUT);
                    CMD(C_STATUS, 2);
                    if (gw.rc == 5) continue;                            /* it ran dry: again */
                    if (gw.rc) FAIL(gw.rc);
                }
                /* half way through the tries: off the track and back, dirt or a bad step */
                if (gw.tries == 4) {
                    MUST(C_SEEK, 3, (uint8_t)(gw.track < 2 ? 1 : gw.track / 2 - 1));
                    MUST(C_SEEK, 3, (uint8_t)(gw.track / 2));
                }
                gw.len = 0;
                MUST(C_READ, 8, 0, 0, 0, 0, (uint8_t)(gw.tries || gw.ask_write ? 3 : 2), 0);
                gw.since = gw_now;
                GW_WAIT(flux_in());
                if (gw.len == FRF_GW_BUFFER) FAIL(E_TOO_MUCH);
                if (gw.len && gw.flux[gw.len - 1] == 0) CMD(C_STATUS, 2);
                else {
                    static const uint8_t status[] = { C_STATUS, 2 };
                    send(status, 2, 0);
                    GW_WAIT(flux_tail());
                    if (!gw.rc) FAIL(E_TIMEOUT);
                    gw.rc = gw.flux[gw.len - 1]; gw.len -= 2;
                }
                if (gw.rc == 4) continue;                                /* it ran over: again */
                if (gw.rc) FAIL(gw.rc);
                if (gw.ask_write) {
                    gw.have = flux_decode(gw.check, 0);
                    if (gw.have == GW_ALL && memcmp(gw.check, gw.image + (uint32_t)gw.track * GW_TRACK, GW_TRACK)) gw.have = 0;
                } else                                                   /* what the last turns gave stays */
                    gw.have = gw.keep = flux_decode(gw.image + (uint32_t)gw.track * GW_TRACK, gw.keep);
            }
            if (gw.have != GW_ALL) {
                if (gw.ask_write) FAIL(E_VERIFY);
                if (!gw.have && gw.track == 0) FAIL(E_NOT_AMIGA);
                for (int s = 0; s < GW_SECTORS; s++)
                    if (!(gw.have >> s & 1u)) { memset(gw.image + (uint32_t)gw.track * GW_TRACK + s * 512, 0, 512); gw.unreadable++; }
                if (gw.unreadable > 40u * GW_SECTORS) FAIL(E_NOT_AMIGA); /* a game's own format: no use as an ADF */
            }
        }
out:
        /* motor off and let go of the drive, whatever happened */
        CMD(C_MOTOR, 4, unit(), 0);
        CMD(C_DESELECT, 2);
        break;
    }
    gw.line = 0;
    gw.error = gw.fail;
    gw.state = gw.fail ? GW_FAILED : gw.ask_write ? GW_WRITE_DONE : GW_READ_DONE;
    kprintf("[GW] %s: %s, track %d, %u sectors unreadable\n", gw.ask_write ? "write" : "read",
            gw.fail ? frf_gw_error_text(gw.fail) : "done", (int)gw.track, (unsigned)gw.unreadable);
    frf_gw_changed(1);
    __atomic_store_n(&gw.ask, (uint8_t)0, __ATOMIC_RELEASE);
}

void frf_gw_service(uint32_t now_ms)
{
    gw_now = now_ms;
    if (!gw.mounted) {
        if (!gw.ask) return;
        gw.line = 0; gw.error = E_UNPLUGGED; gw.state = GW_FAILED;
        frf_gw_changed(1);
        __atomic_store_n(&gw.ask, (uint8_t)0, __ATOMIC_RELEASE);
        return;
    }
    gw_run();
}
