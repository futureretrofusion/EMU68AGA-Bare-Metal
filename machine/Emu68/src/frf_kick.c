/* SPDX-License-Identifier: GPL-2.0-only
 *
 * Kickstart ROMs. The firmware loads one file (initramfs in config.txt): either
 * a ROM as ever, or several one after the other with a list at the end,
 *
 *     KICKSTARTS
 *     2048 CaffeineOS
 *     512 Kickstart 3.1
 *
 * the size in KB and a name for each, in the order they are in. The first is
 * the one that starts. The list decides: what a ROM looks like inside does not
 * say where it ends (the halves of a 1 MB ROM can look like two of 512 KB).
 *
 * With several, all stay in memory of their own and a reset can take another.
 * tests/test_kick.c runs parse and patch on the host.
 */
#include "frf_kick.h"
#include <string.h>

struct frf_kick frf_kick[FRF_KICKS];
int frf_kicks, frf_kick_hooked;
volatile int frf_kick_now, frf_kick_next;
uintptr_t frf_kick_phys;

static uint32_t r16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t r32(const uint8_t *p) { return r16(p) << 16 | r16(p + 2); }
static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void w32(uint8_t *p, uint32_t v) { w16(p, v >> 16); w16(p + 2, v); }

static int list_at(const uint8_t *blob, uint32_t at, uint32_t size)
{
    uint32_t p = at + 10, sum = 0;
    int n = 0;
    while (p < size && blob[p] != '\n') p++;
    while (p < size) {
        uint32_t kb = 0;
        int k = 0;
        while (p < size && (blob[p] == ' ' || blob[p] == '\r' || blob[p] == '\n' || blob[p] == '\t' || !blob[p])) p++;
        if (p >= size) break;
        while (p < size && blob[p] >= '0' && blob[p] <= '9' && kb < 10000) kb = kb * 10 + blob[p++] - '0';
        if ((kb != 256 && kb != 512 && kb != 1024 && kb != 2048) || n == FRF_KICKS) return 0;
        while (p < size && (blob[p] == ' ' || blob[p] == '\t')) p++;
        for (; p < size && blob[p] != '\n' && blob[p] != '\r'; p++)
            if (k < (int)sizeof frf_kick[n].name - 1) frf_kick[n].name[k++] = blob[p] >= 32 && blob[p] < 127 ? (char)blob[p] : '?';
        frf_kick[n].name[k] = 0;
        frf_kick[n].off = sum; frf_kick[n].size = kb << 10;
        sum += kb << 10;
        n++;
    }
    return sum == at ? n : 0;
}
/* how many ROMs: 0 when there is no list, or one that does not fit what is there */
int frf_kick_parse(const uint8_t *blob, uint32_t size)
{
    for (uint32_t at = size > 2048 ? (size - 2048 + 3) & ~3u : 0; at + 12 < size; at += 4) {
        static const char m[] = "KICKSTARTS";
        int i = 0;
        while (i < 10 && blob[at + (uint32_t)i] == (uint8_t)m[i]) i++;
        if (i == 10 && (i = list_at(blob, at, size)) > 0) return i;
    }
    return 0;
}

static uint32_t sum_of(const uint8_t *rom, uint32_t size)
{
    uint32_t s = 0;
    for (uint32_t i = 0; i < size; i += 4) { uint32_t v = r32(rom + i); s += v; if (s < v) s++; }
    return s;
}
/* "strap" chooses the drive the Amiga starts from. In front of it, in empty
   space of the ROM, goes  move.w #FRF_STRAP_WORD,$DFF1F2 ; jmp strap  - so the
   menu can show which drives there are and put one of them first. 1: done.
   A ROM without 64 empty bytes gets it at `spare`, when there is one. Kickstart
   checks its own sum, which is put right. */
#include "frf_usbkeys.h"
static uint8_t *keys_at;                        /* usbkeys in the ROM, or 0 */
int frf_kick_patch(uint8_t *rom, uint32_t base, uint32_t size, uint8_t *spare, uint32_t spare_base)
{
    const int good = sum_of(rom, size) == 0xffffffffu;
    uint32_t tag = 0, room = 0, keys = 0;
    for (uint32_t i = 0; i + 26 <= size && !tag; i += 2) {
        if (r16(rom + i) != 0x4afc || r32(rom + i + 2) != base + i) continue;
        uint32_t name = r32(rom + i + 14) - base, init = r32(rom + i + 22) - base;
        if (name < size - 8 && init < size && !(init & 1) && !(rom[i + 10] & 0x80) && !memcmp(rom + name, "strap", 5) && rom[name + 5] < 33) tag = i;
    }
    if (!tag) return 0;
    for (uint32_t i = size - 64, run = 0; i && !room; i--) {
        run = rom[i] == 0xff ? run + 1 : 0;
        if (run == 64) room = (i + 27) & ~3u;
    }
    if (!room && !spare) return 0;
    keys_at = 0;
    if (size == 524288u) for (uint32_t i = 0, run = 0; i < size && !keys; i++) {
        run = rom[i] == 0xff ? run + 1 : 0;
        if (run == sizeof usbkeys + 512) keys = (i - run + 1 + 67) & ~3u;
    }
    uint8_t *p = room ? rom + room : spare;
    w16(p, 0x33fc); w16(p + 2, FRF_STRAP_WORD); w32(p + 4, 0x00dff1f2);
    if (keys) {                                 /* ... ; tst.w enable ; beq.s 1f ; jsr usbkeys ; 1: jmp strap */
        for (uint32_t i = 0; i < sizeof usbkeys; i++) rom[keys + i] = usbkeys[i];
        keys_at = rom + keys;
        w16(p + 8, 0x4a79); w32(p + 10, base + keys + 2); w16(p + 14, 0x6706);
        w16(p + 16, 0x4eb9); w32(p + 18, base + keys + 8);
        p += 14;
    }
    w16(p + 8, 0x4ef9); w32(p + 10, r32(rom + tag + 22));
    w32(rom + tag + 22, room ? base + room : spare_base);
    if (good) { w32(rom + size - 24, 0); w32(rom + size - 24, ~sum_of(rom, size)); }
    return 1;
}

#ifndef FRF_KICK_TEST
#include "A64.h"
#include "mmu.h"
#include "support.h"
#include "config.h"
#include "DuffCopy.h"
#define HIGH(a) ((uint8_t *)(0xffffff9000000000ull + (uint64_t)(a)))
#include "frf_usb_owner.h"
#define BLOCK 524288u
static uint32_t rom_size;
#define ROM_ATTR (MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED)

/* The RomTags of a Kickstart module, by its name (in the RAM copy only): show -1 counts them, 0 takes them away, 1 puts
 * them back. Also those that were taken away in the file on the card. */
static int usb_tags(uint8_t *rom, uint32_t base, uint32_t size, const char *name, int show)
{
    int n = 0;
    for (uint32_t i = 0; i + 26 <= size; i += 2) {
        if (r32(rom + i + 2) != base + i || (r16(rom + i) != 0x4afc && r16(rom + i) != 0)) continue;
        const uint32_t str = r32(rom + i + 14) - base;
        uint32_t k = 0;
        if (str >= size - 16) continue;
        while (name[k] && rom[str + k] == (uint8_t)name[k]) k++;
        if (name[k] || rom[str + k] >= 33) continue;
        n++;
        if (show < 0) continue;
        w16(rom + i, show ? 0x4afc : 0);
        kprintf("[USB-ROM-GUARD] %s at %08x %s\n", name, base + i, show ? "shown" : "masked in RAM");
    }
    return n;
}
static int usb_all(const char *name, int show)
{
    int n = 0;
    if (rom_size >= 1048576u) n += usb_tags(HIGH(0xe00000), 0xe00000, BLOCK, name, show) + usb_tags(HIGH(0xf80000), 0xf80000, BLOCK, name, show);
    if (rom_size == 2097152u) n += usb_tags(HIGH(0xa80000), 0xa80000, 2 * BLOCK, name, show);
    __asm__ volatile("dsb ish; isb" ::: "memory");
    return n;
}
/* the ROM's USB stack has the keyboard and the mouse: usbkeys brings them to the menu */
static void keys_set(uint32_t v)                /* a long and its opposite: the Kickstart's checksum stays right, or it never starts */
{
    if (!keys_at || r32(keys_at) == v) return;
    w32(keys_at, v); w32(keys_at + 4, ~v);
    __asm__ volatile("dsb ish":::"memory");
}
void frf_kick_keys(int on) { if (keys_at) keys_set((r32(keys_at) & 0xffff0000u) | (on ? 1u : 0u)); }
void frf_kick_taken(int yes) { if (keys_at) keys_set((r32(keys_at) & 0xffffu) | (yes ? 0x10000u : 0u)); }
int frf_kick_usb(int show)
{
#ifdef FRF_PI4_XHCI_HID
    /* the Pi 4's finds the controller in the device tree or not at all: boards/emu68rom.c */
    (void)show;
    return usb_all("xhci.device", -1);
#else
    return usb_all("dwc2usb.device", show);
#endif
}
static void block(uint32_t at, const uint8_t *from)
{
    DuffCopy((uint32_t *)HIGH(at), (const uint32_t *)from, BLOCK / 4);
    mmu_map(at, at, BLOCK, ROM_ATTR, 0);
}
static void swap_bytes(uint32_t at)
{
    uint8_t *p = HIGH(at);
    for (uint32_t i = 0; i < BLOCK; i += 2) { uint8_t t = p[i]; p[i] = p[i + 1]; p[i + 1] = t; }
}
/* Neptune, when it loads a saved setup, takes away every controller the setup does not name. One that was saved on a Pi 3
 * names the Pi 3's: on a Pi 4 all devices were "removed" then, the keyboard and the mouse with them, until power-off. The
 * controller that is here stays; the "Remove" button of its preferences goes another way. (In the RAM copy only.) */
static void neptune_keeps(uint8_t *rom, uint32_t size)
{
    static const uint8_t loop[26] = { 0x4a, 0x68, 0x02, 0x98, 0x67, 0x14, 0x2c, 0x4c, 0x4e, 0xae, 0xff, 0xb2, 0x20,
                                      0x12, 0x67, 0x0e, 0x20, 0x4a, 0x24, 0x40, 0x4a, 0x68, 0x02, 0x98, 0x66, 0xec };
    for (uint32_t i = 0; i + sizeof loop <= size; i += 2) {
        if (rom[i] != 0x4a || rom[i + 1] != 0x68 || memcmp(rom + i, loop, sizeof loop)) continue;
        w16(rom + i + 8, 0x4e71); w16(rom + i + 10, 0x4e71);            /* psdRemHardware */
        kprintf("[USB] Neptune keeps the controller when it loads a setup\n");
    }
}
static void install(const uint8_t *rom, uint32_t size)
{
    static uint8_t f0, a8;                              /* mapped by the ROM before */
    uint8_t *f8 = HIGH(0xf80000);
    kprintf("[BOOT] Loading ROM from %p, size %d\n", rom, size);
    if (f0) { mmu_unmap(0xf00000, BLOCK); f0 = 0; }
    if (a8) { mmu_unmap(0xa80000, 2 * BLOCK); a8 = 0; }
    if (size == 262144) {
        DuffCopy((uint32_t *)f8, (const uint32_t *)rom, 65536);
        DuffCopy((uint32_t *)(f8 + 262144), (const uint32_t *)rom, 65536);
        mmu_map(0xf80000, 0xf80000, BLOCK, ROM_ATTR, 0);
        block(0xe00000, f8);
    } else if (size == 524288) {
        block(0xf80000, rom);
        block(0xe00000, rom);
    } else if (size == 1048576) {
        block(0xe00000, rom);
        block(0xf00000, rom); f0 = 1;
        block(0xf80000, rom + BLOCK);
    } else if (size == 2097152) {
        block(0xe00000, rom);
        block(0xa80000, rom + BLOCK);
        block(0xb00000, rom + 2 * BLOCK); a8 = 1;
        block(0xf80000, rom + 3 * BLOCK);
    } else mmu_map(0xf80000, 0xf80000, BLOCK, ROM_ATTR, 0);
    if (f8[2] == 0xf9 && f8[3] == 0x4e) {
        kprintf("[BOOT] Byte-swapped ROM detected. Fixing...\n");
        swap_bytes(0xf80000); swap_bytes(0xe00000);
        if (f0) swap_bytes(0xf00000);
        if (a8) { swap_bytes(0xa80000); swap_bytes(0xb00000); }
    }
    /* before the USB guard: that one leaves the sum wrong, as it always has */
    if (size == 262144) {
        /* 1.x lives at $FC0000 only; what lies below is a second look at it */
        frf_kick_hooked = frf_kick_patch(f8 + 262144, 0xfc0000, 262144, f8 + 0x3ff00, 0xfbff00);
    } else frf_kick_hooked = size >= BLOCK && frf_kick_patch(f8, 0xf80000, BLOCK, 0, 0);
    if (size <= BLOCK) DuffCopy((uint32_t *)HIGH(0xe00000), (const uint32_t *)f8, BLOCK / 4);
    /* CPU1 drives the USB controller; a ROM driver for the same one would reset it under us (frf_usb_owner.c). */
    rom_size = size;
#ifdef FRF_PI4_XHCI_HID
    usb_all("dwc2usb.device", 0);
#else
    usb_all("dwc2usb.device", frf_usb_now);
#endif
    if (size == 2097152u) neptune_keeps(HIGH(0xa80000), 2 * BLOCK);
    __asm__ volatile("dsb ish; isb" ::: "memory");
    frf_kick_keys(frf_usb_now);
    kprintf("[BOOT] strap %s\n", frf_kick_hooked ? "reports the boot drives" : "not found, no choice of drive");
}
extern const char *frf_settings_kick(void);
void frf_kick_boot(const uint8_t *blob, uint32_t size)
{
    int n = frf_kick_parse(blob, size);
    if (!n) { install(blob, size); return; }
    uint32_t all = frf_kick[n - 1].off + frf_kick[n - 1].size;
    if (frf_kick_phys && all <= FRF_KICK_ROOM) {
        DuffCopy((uint32_t *)HIGH(frf_kick_phys), (const uint32_t *)blob, all / 4);
        frf_kicks = n;
        const char *want = frf_settings_kick();         /* the one in the saved settings, if it is still there */
        for (int i = 1; i < n && want[0]; i++) {
            int j = 0;
            while (j < 27 && want[j] && want[j] == frf_kick[i].name[j]) j++;
            if (want[j] == frf_kick[i].name[j]) { frf_kick_now = frf_kick_next = i; break; }
        }
    }
    kprintf("[BOOT] %d Kickstarts, starting with %s\n", n, frf_kick[frf_kick_now].name);
    install(blob + frf_kick[frf_kick_now].off, frf_kick[frf_kick_now].size);
}
int frf_kick_reset(void)
{
    int k = frf_kick_next;
    if (!frf_kicks || k == frf_kick_now || k < 0 || k >= frf_kicks) return 0;
    kprintf("[KICK] reset into %s\n", frf_kick[k].name);
    install(HIGH(frf_kick_phys) + frf_kick[k].off, frf_kick[k].size);
    frf_kick_now = k;
    return 1;
}
#endif
