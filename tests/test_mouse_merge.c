/* gcc -Wall -Wextra -I machine/Emu68/src/frf_usb tests/test_mouse_merge.c -o /tmp/mm && /tmp/mm
 * SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include "frf_mouse_merge.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main(void)
{
    struct frf_mouse_merge m = { 0 };
#define R(a, i, b) frf_mouse_merge_report(&m, a, i, b)
    CHECK(R(5, 0, 0) == 0 && R(5, 0, 1) == 1 && R(5, 0, 0) == 0 && R(5, 0, 2) == 2 && R(5, 0, 3) == 3 && R(5, 0, 0) == 0);
    /* another interface sends one bad report and is never heard of again */
    CHECK(R(6, 1, 1) == 0 && R(5, 0, 0) == 0 && R(5, 0, 1) == 1 && R(5, 0, 0) == 0 && R(5, 0, 2) == 2 && R(5, 0, 0) == 0);
    /* two real mice: either button, neither lets go of the other's */
    CHECK(R(7, 0, 0) == 0 && R(7, 0, 1) == 1 && R(5, 0, 2) == 3 && R(5, 0, 0) == 1 && R(7, 0, 0) == 0);
    /* unplugged with a button down */
    CHECK(R(7, 0, 1) == 1 && frf_mouse_merge_gone(&m, 7, 0) == 0 && R(5, 0, 1) == 1 && R(5, 0, 0) == 0);
    /* the address again, for something else: nothing carried over */
    CHECK(R(7, 0, 1) == 0 && R(7, 0, 0) == 0 && R(7, 0, 1) == 1 && R(7, 0, 0) == 0);
    for (int i = 20; i < 40; i++) (void)R(i, 0, 0);
    CHECK(R(50, 0, 1) == 1 && R(5, 0, 1) == 1);
    puts("mouse buttons: all checks passed"); return 0;
}
