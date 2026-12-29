/* SPDX-License-Identifier: GPL-2.0-only
 * The buttons of all mice as one mouse. A button counts from an interface only
 * once that interface has reported it up: receivers and gamepads have mouse
 * interfaces that send one report with a bit set and then nothing, and with the
 * left button held for good the Amiga takes no click at all. */
#ifndef FRF_MOUSE_MERGE_H
#define FRF_MOUSE_MERGE_H
#include <stdint.h>
#define FRF_MOUSE_SLOTS 8u
struct frf_mouse_slot { uint8_t addr, idx, buttons, up; };
struct frf_mouse_merge { struct frf_mouse_slot s[FRF_MOUSE_SLOTS]; };
static inline uint8_t frf_mouse_merge_all(const struct frf_mouse_merge *m)
{
    uint8_t all = 0;
    for (unsigned i = 0; i < FRF_MOUSE_SLOTS; i++)
        if (m->s[i].addr) all |= m->s[i].buttons & m->s[i].up;
    return all;
}
static inline uint8_t frf_mouse_merge_report(struct frf_mouse_merge *m, uint8_t addr, uint8_t idx, uint8_t buttons)
{
    struct frf_mouse_slot *p = 0;
    for (unsigned i = 0; i < FRF_MOUSE_SLOTS && !p; i++)
        if (m->s[i].addr == addr && m->s[i].idx == idx) p = &m->s[i];
    for (unsigned i = 0; i < FRF_MOUSE_SLOTS && !p; i++)
        if (!m->s[i].addr) { p = &m->s[i]; p->addr = addr; p->idx = idx; p->up = 0; }
    if (!p) return frf_mouse_merge_all(m) | buttons;
    p->buttons = buttons;
    p->up |= (uint8_t)~buttons;
    return frf_mouse_merge_all(m);
}
static inline uint8_t frf_mouse_merge_gone(struct frf_mouse_merge *m, uint8_t addr, uint8_t idx)
{
    for (unsigned i = 0; i < FRF_MOUSE_SLOTS; i++)
        if (m->s[i].addr == addr && m->s[i].idx == idx) m->s[i] = (struct frf_mouse_slot){ 0, 0, 0, 0 };
    return frf_mouse_merge_all(m);
}
#endif
