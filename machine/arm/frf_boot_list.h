/* Kickstart's list of drives it can start from. SPDX-License-Identifier: GPL-2.0-only
 * tests/test_boot_list.c runs it on a made-up machine. All of it is the guest's
 * memory: nothing in there is taken for true. */
#ifndef FRF_BOOT_LIST_H
#define FRF_BOOT_LIST_H
#include <stdint.h>
#define FRF_BOOT_DRIVES 12
#define FRF_BOOT_NAME 20
struct frf_boot_drive { char name[FRF_BOOT_NAME]; int pri; uint32_t node; };
typedef uint8_t *(*frf_guest_at)(uint32_t a, uint32_t n);

static uint32_t bl_r32(frf_guest_at at, uint32_t a) { uint8_t *p = a & 1 ? 0 : at(a, 4); return p ? (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3] : 0; }
static void bl_w32(frf_guest_at at, uint32_t a, uint32_t v) { uint8_t *p = at(a, 4); if (p) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; } }
static int bl_text(frf_guest_at at, uint32_t a, const char *s) { for (int i = 0;; i++) { uint8_t *p = at(a + (uint32_t)i, 1); if (!p || *p != (uint8_t)s[i]) return 0; if (!s[i]) return 1; } }
static uint32_t bl_mountlist(frf_guest_at at)
{
    uint32_t n = bl_r32(at, bl_r32(at, 4) + 378);         /* ExecBase->LibList */
    for (int i = 0; i < 200 && n && bl_r32(at, n); i++, n = bl_r32(at, n))
        if (bl_text(at, bl_r32(at, n + 10), "expansion.library")) return n + 74;
    return 0;
}
static int bl_name(frf_guest_at at, uint32_t node, char *o)
{
    uint32_t dev = bl_r32(at, node + 16), s = bl_r32(at, dev + 40) << 2;     /* bn_DeviceNode, dn_Name: a BSTR */
    uint8_t *l = dev && s ? at(s, 1) : 0;
    int k = 0;
    if (!l || !*l) return 0;
    for (; k < *l && k < FRF_BOOT_NAME - 1; k++) { uint8_t *c = at(s + 1 + (uint32_t)k, 1); if (!c || !*c) break; o[k] = *c >= 32 && *c < 127 ? (char)*c : '?'; }
    o[k] = 0;
    return k;
}
/* the drives that can start it, in the order it would try them */
static int frf_boot_list_read(frf_guest_at at, struct frf_boot_drive *d)
{
    uint32_t list = bl_mountlist(at), n = list ? bl_r32(at, list) : 0;
    int k = 0;
    for (int i = 0; i < 64 && n && bl_r32(at, n) && k < FRF_BOOT_DRIVES; i++, n = bl_r32(at, n)) {
        uint8_t *p = at(n, 20);
        if (!p) break;
        d[k].pri = (int8_t)p[9]; d[k].node = n;
        if (d[k].pri > -128 && bl_name(at, n, d[k].name)) k++;
    }
    return k;
}
/* `name` before all others, floppies too; "DF0": the floppy before the hard drives. 0: no such drive */
static int frf_boot_list_first(frf_guest_at at, const char *name)
{
    struct frf_boot_drive d[FRF_BOOT_DRIVES];
    uint32_t list = bl_mountlist(at);
    int n = frf_boot_list_read(at, d), floppy = name[0] == 'D' && name[1] == 'F' && name[2] == '0' && !name[3];
    for (int i = 0; i < n; i++) {
        int k = 0;
        while (name[k] && name[k] == d[i].name[k]) k++;
        if (name[k] || d[i].name[k]) continue;
        uint32_t a = d[i].node, next = bl_r32(at, a), prev = bl_r32(at, a + 4), first;
        if (!at(next, 8) || !at(prev, 8)) return 0;
        bl_w32(at, prev, next); bl_w32(at, next + 4, prev);              /* Remove */
        first = bl_r32(at, list);
        bl_w32(at, a, first); bl_w32(at, a + 4, list);                   /* AddHead */
        bl_w32(at, first + 4, a); bl_w32(at, list, a);
        at(a, 20)[9] = 127;
        return 1;
    }
    if (!floppy) return 0;
    /* a strap that adds DF0 by itself does so at priority 5 */
    for (int i = 0; i < n; i++) if (d[i].pri > 4) at(d[i].node, 20)[9] = 4;
    return 1;
}
#endif
