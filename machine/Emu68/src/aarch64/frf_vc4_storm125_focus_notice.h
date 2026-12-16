/* SPDX-License-Identifier: GPL-2.0-only
 * The upstream AGA-STORM 1.125 VideoCore.card (both VC4 and VC6)
 * writes a 16-bit $8000 (native) / $8001 (RTG) to $DFF1F2.
 * This validates and captures the hint; it MUST NOT immediately
 * override FRF's proven HVS display-list arbitration.  That would
 * steal HDMI from an active WHDLoad frame.
 */
#ifndef FRF_VC4_STORM125_FOCUS_NOTICE_H
#define FRF_VC4_STORM125_FOCUS_NOTICE_H
#include <stdint.h>
typedef struct {uint32_t updates;uint8_t rtg_front;} frf_vc4_focus_notice;
static inline int frf_vc4_focus_accept(frf_vc4_focus_notice *s,
                                      uint16_t v)
{
    if(!s || (v!=0x8000u && v!=0x8001u)) return 0;
    s->rtg_front=(uint8_t)(v&1u);
    ++s->updates;
    return 1;
}
#endif
