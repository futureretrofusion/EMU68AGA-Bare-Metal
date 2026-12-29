/* gcc -I machine/Emu68/src/frf_usb/native tests/test_osd_hotkeys.c machine/Emu68/src/frf_usb/native/frf_native_keyboard.c -o /tmp/hk && /tmp/hk
 * SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include "frf_native_keyboard.h"
static int menu, n; static uint8_t out[64];
void frf_vcia_osd_hotkey(void) { menu++; }
static void emit(void *c, uint8_t raw) { (void)c; out[n++] = raw; }
static struct frf_native_keyboard s;
static void rep(uint8_t mod, uint8_t k) { uint8_t r[8] = { mod, 0, k }; n = 0; frf_native_keyboard_report(&s, r, emit, 0); }
static int has(uint8_t raw) { return memchr(out, raw, (size_t)n) != 0; }
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void)
{
    rep(0, 0x45); CHECK(n == 1 && out[0] == 0x7e); rep(0, 0); CHECK(n == 1 && out[0] == 0xfe);
    rep(0, 0x44); CHECK(n == 0); rep(0, 0); CHECK(n == 0 && !menu);                                  /* F11 alone */
    rep(1, 0); rep(1, 0x42); CHECK(menu == 1 && !has(0x58)); rep(1, 0x42); CHECK(menu == 1); rep(0, 0x42); CHECK(!has(0xd8) && !has(0x58)); rep(0, 0); CHECK(!has(0xd8));
    rep(0x10, 0x42); CHECK(menu == 2 && !has(0x58)); rep(0x10, 0); CHECK(!has(0xd8)); rep(0, 0);     /* right Ctrl, released first */
    rep(0, 0x42); CHECK(menu == 2 && has(0x58)); rep(1, 0x42); CHECK(menu == 2); rep(0, 0); CHECK(has(0xd8));
    rep(3, 0x42); CHECK(menu == 2 && has(0x58)); rep(0, 0); CHECK(has(0xd8));                       /* Ctrl Shift F9 stays the Amiga's */
    rep(3, 0x45); CHECK(menu == 3); rep(0, 0); rep(3, 0x44); CHECK(frf_native_keyboard_take_reboot(&s) == 1 && menu == 3); rep(0, 0);
    rep(2, 0); rep(2, 0x45); CHECK(has(0x7c) && !has(0x7e) && menu == 3); rep(0, 0); rep(0x20, 0x45); CHECK(has(0x7c)); rep(0, 0); rep(0, 0x48); CHECK(has(0x7c)); rep(0, 0);   /* Shift F12, Pause */
    rep(0, 0x49); CHECK(n == 1 && out[0] == 0x5f); rep(0, 0); CHECK(n == 1 && out[0] == 0xdf);      /* Insert: Help */
    rep(0, 0x4c); CHECK(n == 1 && out[0] == 0x46); rep(0, 0); CHECK(n == 1 && out[0] == 0xc6);      /* Delete: Del */
    puts("hotkeys: all checks passed"); return 0;
}
