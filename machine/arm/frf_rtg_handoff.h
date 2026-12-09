/* EMU68AGA bare-metal: RTG/AGA HDMI HVS ownership policy.
 * SPDX-License-Identifier: GPL-2.0-only
 * Pure state machine; no HVS writes or application-specific behavior.
 */
#ifndef FRF_RTG_HANDOFF_H
#define FRF_RTG_HANDOFF_H
#include <stdint.h>

typedef struct {
    uint32_t boot_list;
    uint32_t external_list;
    unsigned frames;
    unsigned external_stable;
    unsigned rtg_owns;
    unsigned saw_native_off;
    unsigned prev_native;
    unsigned takeovers;
    unsigned returns;
    unsigned force_pal_until_rtg;
    unsigned pal_seen_native;
    unsigned reset_desktop_guard;
    unsigned new_external_stable;
    uint32_t new_external_list;
} frf_rtg_handoff;

static inline void frf_rtg_handoff_init(frf_rtg_handoff *h, uint32_t boot)
{
    *h = (frf_rtg_handoff){0};
    h->boot_list = boot;
}

/* A guest warm reset unconditionally revokes *previous* P96 ownership.
 * Do not reactivate the pre-reset RTG desktop merely because its old HVS
 * list is still visible. Require a new native PAL frame and a later
 * native-off transition with a stable external P96 list. */
static inline void frf_rtg_handoff_guest_pal_reset(frf_rtg_handoff *h)
{
    uint32_t boot=h->boot_list;
    frf_rtg_handoff_init(h,boot);
    h->force_pal_until_rtg=1u;
}
static inline int frf_rtg_handoff_pal_gate(frf_rtg_handoff *h,
                                           int native,int external_valid,
                                           uint32_t live,int own_visible)
{
    if (!h->force_pal_until_rtg) return 0;
    /* Our PAL HVS list being selected establishes a fresh reset-era native
     * phase even when Kickstart uses COLOR00 without bitplanes. */
    if (own_visible && !external_valid) h->pal_seen_native=1u;
    if (native) {
        h->pal_seen_native=1u;
        h->new_external_stable=0u;
    } else if (h->pal_seen_native && own_visible && external_valid) {
        if (live==h->new_external_list)
            ++h->new_external_stable;
        else {
            h->new_external_list=live;
            h->new_external_stable=1u;
        }
        /* The first post-native valid external list is a deliberate
         * P96 claim. A second-frame requirement cannot work here:
         * native HVS would reclaim the list on the intervening frame. */
        if (h->new_external_stable>=1u) {
            h->force_pal_until_rtg=0u;
            h->rtg_owns=1u;
            h->reset_desktop_guard=1u;
            h->saw_native_off=1u;
            return 0;
        }
    } else {
        h->new_external_stable=0u;
    }
    return 1;
}

/* After a warm reset, ignore residual AGA/Copper activity on the RTG desktop.
 * A genuinely varied native frame re-enables ordinary AGA screen claims. */
static inline int frf_rtg_reset_native_claim(frf_rtg_handoff *h,int picture)
{
    if (!h->reset_desktop_guard) return 1;
    if (!picture) return 0;
    h->reset_desktop_guard=0;
    return 1;
}

/* Call once per completed AGA frame.
 * external_valid is a checked VC4/VC6 HVS display-list distinct from ours.
 * A new external GPU display list is evidence P96 or another output owner
 * has taken HDMI. Do not steal it back merely because AGA is still rendering.
 *
 * Reclaim native output only after a native-blank -> native-active edge,
 * which is the normal handover on a WHDLoad/native screen transition.
 */
static inline int frf_rtg_handoff_step(frf_rtg_handoff *h,
                                        uint32_t live,
                                        uint32_t own_a, uint32_t own_b,
                                        int native, int external_valid,
                                        int had_aga_output)
{
    int external = external_valid &&
                   live != 0 && live != own_a && live != own_b &&
                   live != h->boot_list;
    int rising = native && !h->prev_native;
    (void)had_aga_output; /* validated external list is ownership evidence immediately */
    if (external) {
        if (!h->rtg_owns) {
            ++h->takeovers;
            h->rtg_owns = 1;
            h->saw_native_off = 0;
        }
        h->external_list = live;
    }
    if (h->rtg_owns) {
        if (!native) h->saw_native_off = 1;
        if (rising && h->saw_native_off) {
            h->rtg_owns = 0;
            h->saw_native_off = 0;
            h->external_stable = 0;
            ++h->returns;
        }
    }
    h->prev_native = !!native;
    if (h->frames < 0xffffu) ++h->frames;
    return h->rtg_owns;
}
/* Blank pixels are not an ownership request. Keep presenting the actual
 * rendered frame while our native list owns HDMI. Explicit RTG yield wins. */
static inline int frf_native_present(int native, int own_list, int rtg_owns, int explicit_yield)
{
    return !rtg_owns && !explicit_yield && (native || own_list);
}
/* Standalone WHDLoad may restore the desktop without re-writing its HVS
 * list. Track desktop context independently of blank frame count. */
typedef struct {
    uint32_t os_vbr;
    uint64_t os_copper;
    unsigned known, vbr_away, copper_away, restored, release_latch;
    uint32_t candidate_vbr;
    uint64_t candidate_copper;
    unsigned desktop_stable;
} frf_desktop_return;
static inline int frf_desktop_return_step(frf_desktop_return *d,
        int desktop, int own, int native, uint32_t vbr, uint64_t copper, int explicit_leave)
{
    if (explicit_leave) {
        d->release_latch = 1; d->restored = 0;
        d->vbr_away = d->copper_away = 0;
        return 1;
    }
    /* Wait for a genuinely inactive native display after release, then
       permit the next native screen to claim HDMI. */
    if (d->release_latch) {
        if (!native) d->release_latch = 0;
        return 1;
    }
    if (desktop && !own && !native) {
        if (!d->known) {
            d->os_vbr = vbr; d->os_copper = copper; d->known = 1;
        } else if (vbr == d->os_vbr && copper && !d->os_copper) {
            d->os_copper = copper;
        }
        /* Refresh baseline only after a stable external desktop, not a
           brief pre-game VBR change before its first rendered frame. */
        if (vbr != d->candidate_vbr || copper != d->candidate_copper) {
            d->candidate_vbr = vbr; d->candidate_copper = copper;
            d->desktop_stable = 0;
        } else if (d->desktop_stable < 100u && ++d->desktop_stable == 100u) {
            d->os_vbr = vbr; d->os_copper = copper;
        }
        d->vbr_away = d->copper_away = d->restored = 0;
        return 0;
    }
    d->desktop_stable = 0;
    if (!own || !d->known) return 0;
    if (vbr != d->os_vbr) d->vbr_away = 1;
    if (d->os_copper && copper && copper != d->os_copper) d->copper_away = 1;
    /* A moved VBR returning to its desktop value is evidence of an exit;
       NoVBRMove can instead restore a known nonzero OS Copper list.
       Require blanking and two consecutive matching observations. */
    int vbr_restored = d->vbr_away && vbr == d->os_vbr;
    int cop_restored = d->copper_away && d->os_copper && copper == d->os_copper && vbr == d->os_vbr;
    if (!native && (vbr_restored || cop_restored)) {
        if (++d->restored >= 2) {
            d->vbr_away = d->copper_away = d->restored = 0;
            return 1;
        }
    } else d->restored = 0;
    return 0;
}
/* A desktop-to-AGA transition needs a real picture, not merely DMA on.
 * Only gate a new claim over an external desktop; never gate ongoing games.
 * Three consecutive useful frames filter one-frame register/Copper changes.
 * A changed Copper with unchanged VBR supports NoVBRMove and native screens.
 * With no baseline, real picture data alone is the fallback.
 */
typedef struct {
    unsigned useful_run;
} frf_native_claim;
static inline int frf_native_claim_step(frf_native_claim *c,
        const frf_desktop_return *d, int desktop, int own, int native,
        int display_lines, int had_data, uint32_t vbr, uint64_t copper, int picture)
{
    if (own || !desktop) { c->useful_run = 0; return native; }
    int os_context = d->known && d->os_copper &&
                     vbr == d->os_vbr && copper == d->os_copper;
    /* OS-managed screens can share COP1LC, COP2LC and VBR. A varied
       visible picture is stronger evidence than that register identity.
       Blank/flat placeholders do not get this override. */
    if (!native || display_lines < 16 || !had_data ||
        ((!copper || os_context) && !picture)) {
        c->useful_run = 0;
        return 0;
    }
    unsigned needed = (!copper || os_context) ? 5u : 3u;
    if (c->useful_run < needed) ++c->useful_run;
    return c->useful_run >= needed;
}
/* Sample the interior of the actual playfield, not the black letterbox.
 * Ignore alpha and require multiple samples different from the first.
 * The sampler reads only a completed frame, never modifies any page. */
static inline int frf_visible_picture(const uint32_t *frame,int width,int height,
                                      int x0,int x1,int y0,int y1)
{
    if(!frame || width<=0 || height<=0) return 0;
    if(x0<0)x0=0;
    if(y0<0)y0=0;
    if(x1>width)x1=width;
    if(y1>=height)y1=height-1;
    if(x1-x0<16 || y1-y0<15) return 0;
    int dx=x1-x0,dy=y1-y0+1;
    uint32_t base=frame[(y0+dy/8)*width+x0+dx/8]&0xffffffu;
    unsigned diff=0, same=0;
    for(int j=1;j<=7;j++)
        for(int i=1;i<=15;i++){
            uint32_t v=frame[(y0+dy*j/8)*width+x0+dx*i/16]&0xffffffu;
            if(v!=base)++diff;else ++same;
        }
    return diff>=4 && same>=1;
}

/* RC2 Pi3 HVS blanking guard.
 * R149B correctly keeps a native game visible during intentional zero-DMA
 * frames. RC1, however, used the fact that our HVS list was still selected
 * as an INDEFINITE reason to keep presenting native output after AGS quit.
 *
 * Preserve ongoing sandbox/game sessions without timeout. Outside a native
 * session, permit the old 1.123-1P RTG hand-back after a bounded sequence
 * of genuinely non-native frames, and only with a validated desktop list.
 * At 50Hz the 75-frame grace period is 1.5 seconds; it filters transient
 * native blanks but is NOT permission to take over an active game.
 */
/* The emulator can report native_active=1 for a uniform COLOR00-only
 * Workbench screen with no bitplane picture, even after an app has exited.
 * That is not evidence of an active game once the sandbox is closed and
 * a validated P96 desktop is ready. Keep the original result for an active
 * WHDLoad sandbox or until an RTG destination actually exists. */
static inline int frf_native_exit_effective_claim(int raw_native,
                 int had_picture_data, int sandbox_active, int desktop_valid)
{
    return !!raw_native && (had_picture_data || sandbox_active || !desktop_valid);
}

typedef struct {
    unsigned exit_idle_frames;
    unsigned releases;
} frf_native_exit_guard;
static inline int frf_native_exit_hold_step(frf_native_exit_guard *g,
                 int native, int own_list, int sandbox_active,
                 int desktop_list_valid, int force_pal_reset)
{
    if (!own_list || native) {
        g->exit_idle_frames=0;
        return !!native;
    }
    if (sandbox_active || force_pal_reset || !desktop_list_valid) {
        g->exit_idle_frames=0;
        return 1;
    }
    if (g->exit_idle_frames < 75u) ++g->exit_idle_frames;
    if (g->exit_idle_frames == 75u) {
        ++g->releases;
        /* Exactly one counter increment per completed idle episode. */
        ++g->exit_idle_frames;
        return 0;
    }
    return g->exit_idle_frames < 75u;
}
#endif
