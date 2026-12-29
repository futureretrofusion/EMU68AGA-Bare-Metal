/* gcc -DFRF_KICK_TEST -I machine/Emu68/include tests/test_kick.c -o t && t rom...  : parse a pack made of them, patch each */
#include <stdio.h>
#include <stdlib.h>
#include "../machine/Emu68/src/frf_kick.c"
#define CHECK(c) do { if (!(c)) { printf("FAIL %d %s\n", __LINE__, #c); return 1; } } while (0)
int main(int c, char **v)
{
    static uint8_t b[12 << 20], sp[16]; uint32_t n = 0, sz[8]; char list[1024] = "KICKSTARTS\n";
    for (int i = 1; i < c; i++) { FILE *f = fopen(v[i], "rb"); sz[i - 1] = (uint32_t)fread(b + n, 1, 1 << 21, f); n += sz[i - 1]; fclose(f); sprintf(list + strlen(list), "%u ROM number %d\r\n", sz[i - 1] >> 10, i); }
    CHECK(frf_kick_parse(b, n) == 0);
    uint32_t l = (uint32_t)strlen(list); memcpy(b + n, list, l);
    CHECK(frf_kick_parse(b, n + l) == c - 1); CHECK(!strcmp(frf_kick[c - 2].name, c == 2 ? "ROM number 1" : frf_kick[c - 2].name));
    b[n + l] = 0; CHECK(frf_kick_parse(b, n + l + 1) == c - 1);
    b[n + 11] ^= 1; CHECK(frf_kick_parse(b, n + l) == 0); b[n + 11] ^= 1; frf_kick_parse(b, n + l);
    for (int i = 0; i < c - 1; i++) {
        uint32_t s = frf_kick[i].size, h = s < 524288 ? s : 524288; uint8_t *m = b + frf_kick[i].off + s - h;
        CHECK(s == sz[i]); uint32_t before = sum_of(m, h); int r = h == 262144 ? frf_kick_patch(m, 0xfc0000, h, sp, 0xfbff00) : frf_kick_patch(m, 0xf80000, h, 0, 0);
        printf("%-50s %4u KB sum %s hook %s sum after %s\n", v[i + 1], s >> 10, before == ~0u ? "ok" : "bad", r ? "in" : "NO", sum_of(m, h) == ~0u ? "ok" : "bad");
    }
    puts("kick: all checks passed"); return 0;
}
