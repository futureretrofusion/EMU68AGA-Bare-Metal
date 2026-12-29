/* gcc -I machine/arm tests/test_boot_list.c -o t && t */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "frf_boot_list.h"
static uint8_t m[65536];
static uint8_t *at(uint32_t a, uint32_t n) { return a < sizeof m && n <= sizeof m - a ? m + a : 0; }
static void L(uint32_t a, uint32_t v) { bl_w32(at, a, v); }
static void drive(uint32_t n, const char *s, int pri) { m[n + 9] = (uint8_t)pri; m[n + 8] = 16; L(n + 16, n + 0x40); L(n + 0x40 + 40, (n + 0x80) >> 2); m[n + 0x80] = (uint8_t)strlen(s); memcpy(m + n + 0x81, s, strlen(s)); }
static void link3(uint32_t list, uint32_t *n, int k) { uint32_t p = list; for (int i = 0; i < k; i++) { L(p, n[i]); L(n[i] + 4, p); p = n[i]; } L(p, list + 4); L(list + 8, p); L(list + 4, 0); }
static void setup(void)
{
    memset(m, 0, sizeof m); L(4, 0x1000); uint32_t libs[2] = { 0x2000, 0x3000 }; link3(0x1000 + 378, libs, 2);
    L(0x200a, 0x2100); strcpy((char *)m + 0x2100, "dos.library"); L(0x300a, 0x3100); strcpy((char *)m + 0x3100, "expansion.library");
    uint32_t d[4] = { 0x4000, 0x5000, 0x6000, 0x7000 }; drive(0x4000, "DH0", 10); drive(0x5000, "Work", 0); drive(0x6000, "UMSD0", -5); drive(0x7000, "NoBoot", -128);
    link3(0x3000 + 74, d, 4);
}
#define CHECK(c) do { if (!(c)) { printf("FAIL %d %s\n", __LINE__, #c); return 1; } } while (0)
int main(void)
{
    struct frf_boot_drive d[FRF_BOOT_DRIVES];
    setup(); CHECK(frf_boot_list_read(at, d) == 3 && !strcmp(d[0].name, "DH0") && !strcmp(d[2].name, "UMSD0") && d[2].pri == -5);
    CHECK(frf_boot_list_first(at, "UMSD0")); CHECK(frf_boot_list_read(at, d) == 3 && !strcmp(d[0].name, "UMSD0") && d[0].pri == 127 && !strcmp(d[1].name, "DH0") && !strcmp(d[2].name, "Work"));
    { uint32_t l = 0x3000 + 74, n = bl_r32(at, l + 8), k = 0; for (; bl_r32(at, n + 4); n = bl_r32(at, n + 4)) k++; CHECK(k == 4 && n == l); }     /* backwards too */
    CHECK(frf_boot_list_first(at, "UMSD0") && frf_boot_list_read(at, d) == 3); CHECK(!frf_boot_list_first(at, "Gone"));
    setup(); CHECK(frf_boot_list_first(at, "DF0")); frf_boot_list_read(at, d); CHECK(d[0].pri == 4 && d[1].pri == 0);
    L(4, 0); CHECK(!frf_boot_list_read(at, d) && !frf_boot_list_first(at, "DH0"));
    for (int i = 0; i < 300000; i++) { setup(); for (int k = 0; k < 6; k++) m[(k & 1 ? 0x3000 : 0x1000) + rand() % 0x4100] = (uint8_t)rand(); frf_boot_list_read(at, d); frf_boot_list_first(at, i & 1 ? "Work" : "DF0"); }
    puts("boot list: all checks passed"); return 0;
}
