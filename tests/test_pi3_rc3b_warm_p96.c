#include <assert.h>
#include <stdio.h>
#include "../machine/arm/frf_rtg_handoff.h"
int main(void) {
frf_rtg_handoff h; frf_rtg_handoff_init(&h,0x200); h.rtg_owns=1;
frf_rtg_handoff_guest_pal_reset(&h);
assert(frf_rtg_handoff_pal_gate(&h,0,1,0x300,1));
assert(!h.rtg_owns && !h.pal_seen_native);
assert(frf_rtg_handoff_pal_gate(&h,0,0,0x400,1));
assert(h.pal_seen_native);
assert(frf_rtg_handoff_pal_gate(&h,1,1,0x500,1));
assert(!frf_rtg_handoff_pal_gate(&h,0,1,0x500,1));
assert(h.rtg_owns && !h.force_pal_until_rtg);
assert(h.reset_desktop_guard);
assert(!frf_rtg_reset_native_claim(&h,0));
assert(h.reset_desktop_guard);
assert(frf_rtg_reset_native_claim(&h,1));
assert(!h.reset_desktop_guard);
puts("PASS RC3B reset: stale external gated, native fallback seen, new P96 reclaimed"); return 0; }
