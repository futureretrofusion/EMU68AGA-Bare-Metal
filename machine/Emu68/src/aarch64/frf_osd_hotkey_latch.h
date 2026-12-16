/* SPDX-License-Identifier: GPL-2.0-only
 * Keep an HID OSD press until native framebuffer ownership is stable.
 * Independent of Core1 USB and HVS modules; regression-testable on host.
 */
#ifndef FRF_OSD_HOTKEY_LATCH_H
#define FRF_OSD_HOTKEY_LATCH_H
#include <stdint.h>
typedef struct {
    uint32_t seen;
    uint64_t deadline;
    uint8_t pending;
} frf_osd_hotkey_latch;
/* returns 1=open/close OSD, 0=waiting/no event, -1=expired on RTG.
 * A keypress is edge-triggered by native HID state. 500ms window prevents
 * transient PAL/RTG HVS ownership changes from silently losing F12.
 * It cannot spawn an OSD on a later WHDLoad game after this window expires.
 */
static inline int frf_osd_hotkey_step(frf_osd_hotkey_latch *l,
    uint32_t requests, int native, uint64_t now, uint64_t frequency)
{
    if (requests != l->seen) {
        l->seen=requests;
        l->pending=1;
        l->deadline=now+(frequency/2u);
    }
    if (!l->pending) return 0;
    if (native) {
        l->pending=0;
        return 1;
    }
    if (now>=l->deadline) {
        l->pending=0;
        return -1;
    }
    return 0;
}
#endif
