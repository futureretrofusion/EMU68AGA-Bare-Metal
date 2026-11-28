/* AGA-STORM — učitavanje izvana snimljenog stanja chipseta (snimke profila WinUAE).
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include "internal.h"

void aga_set_color(aga_t *a, int index, uint32_t rgb)
{
    a->color[index & 255] = rgb & 0xFFFFFF;
    a->color_aga[index & 255] = rgb & 0xFFFFFF;   /* također AGA sjena ECS načina */
    a->bright_dirty = 1;            /* posvijetljena paleta, na sljedećem retku */
}

static int is_strobe_or_readonly(uint32_t reg)
{
    if (reg < 0x020) return 1;                       /* blok samo za čitanje - tu se ne piše */
    switch (reg) {
    case COPJMP1: case COPJMP2: case COPINS: case BLTSIZE: case BLTSIZH:
    case STREQU: case STRVBL: case STRHOR: case STRLONG:
    case DSKPTH: case DSKPTL: case DSKLEN: case DSKDAT: case DSKSYNC:
    case SERDAT: case SERPER: case POTGO: case JOYTEST: case REFPTR:
    case VPOSW: case VHPOSW: case HHPOSW:
    case DENISEID: case NOOP:
        return 1;
    default:
        return 0;
    }
}

void aga_load_registers(aga_t *a, const uint16_t *regs)
{
    /* redoslijed je važan: FMODE/BPLCON3 prije boja i spriteova; SET/CLR
       registri apsolutni. Ne dirajte redoslijed. Stvarno, jebote. */
    a->hpos = 0; a->vpos = 0;
    /* redak 0 kratak, kao nakon reset-a (NTSC: faza dugih/kratkih redaka,
       dakako) */
    a->maxhpos = aga_short_line(a);
    a->lol = 0;
    /* BLTBDAT below is shifted into B's hold through the B shifter's previous
       word: that starts at 0, as when a blit starts, not with whatever the
       core held before */
    a->blt.bold = 0;
    aga_custom_wput(a, FMODE, regs[FMODE >> 1]);
    aga_custom_wput(a, BPLCON0, regs[BPLCON0 >> 1]);
    aga_custom_wput(a, BPLCON3, regs[BPLCON3 >> 1]);
    for (uint32_t reg = 0x020; reg < 0x200; reg += 2) {
        if (is_strobe_or_readonly(reg)) continue;
        if (reg >= COLOR00 && reg < COLOR00 + 64) continue;     /* paleta dolazi iz agaColors */
        if (reg == DMACON || reg == INTENA || reg == INTREQ || reg == ADKCON) continue;
        if (reg >= SPR0POS && reg < SPR0POS + 64 && (reg & 6) == 4) continue; /* SPRxDATA: aktivira sprite; preskoči */
        aga_custom_wput(a, reg, regs[reg >> 1]);
    }
    /* sprite DATA/DATB upisani nakon CTL-a da bi se aktivirali kao u snimci */
    for (int n = 0; n < 8; n++) {
        aga_custom_wput(a, SPR0POS + n * 8 + 6, regs[(SPR0POS + n * 8 + 6) >> 1]);
        if (regs[(SPR0POS + n * 8 + 4) >> 1] || regs[(SPR0POS + n * 8 + 6) >> 1])
            aga_custom_wput(a, SPR0POS + n * 8 + 4, regs[(SPR0POS + n * 8 + 4) >> 1]);
    }
    a->dmacon = regs[DMACON >> 1] & 0x07FF;
    a->intena = regs[INTENA >> 1] & 0x7FFF;
    a->intreq = regs[INTREQ >> 1] & 0x7FFF;
    a->adkcon = regs[ADKCON >> 1] & 0x7FFF;
    aud_dmacon_changed(a, 0, a->dmacon);
    aga_update_ipl(a);
    a->cop.pc = a->cop.cop1lc;
    a->cop.state = COP_read1;
    a->cop.delay = 2;            /* kao nakon vertikalnog blanka: prvo čitanje u ciklusu 6 */
    a->nchanges = 0;
    pf_start_line(a);
    cop_start_line(a);
    beam_publish(a);
}

/* AGA-STORM 1.123 save-state core, adapted to the FRF standalone fork.
 * The upstream layout copies struct aga. Our fork also has host callbacks,
 * a separately allocated virtual floppy controller, atomic beam publication,
 * three external HVS pages and an embedded two-page scratch area.
 * Do not serialize host addresses or pixels; do not restore live ownership.
 *
 * This format is an internal, same-build, same-endian trusted image, not the
 * on-disk WHDLoad container. Checksum detects accidental corruption, not
 * hostile forgery. Full guest-side lifecycle and paused CPU integration are
 * required before exposing it to users.
 */
#include <stddef.h>
#define FRF_STATE_MAGIC 0x46525331u /* FRS1 */
#define FRF_STATE_VERSION 0x00031501u
struct frf_state_header {
    uint32_t magic, version, payload_bytes, chipmask, checksum, layout;
};
struct frf_state_span { size_t off, len; };
#define FRF_KEEP(member) { offsetof(struct aga,member), sizeof(((struct aga*)0)->member) }
/* Sorted by the actual layout. Preserve rather than importing any pointer,
   asynchronous beam word, live framebuffer index or trace allocation. */
static const struct frf_state_span frf_keep[] = {
    FRF_KEEP(hooks), FRF_KEEP(chip), FRF_KEEP(chipmask),
    FRF_KEEP(log), FRF_KEEP(log_user), FRF_KEEP(beam_word),
    FRF_KEEP(fb), FRF_KEEP(fb_external), FRF_KEEP(fb_count),
    FRF_KEEP(fb_store), FRF_KEEP(fb_cur), FRF_KEEP(fb_done),
    FRF_KEEP(dsk),
#ifdef AGA_TRACE
    FRF_KEEP(trace), FRF_KEEP(trace_cur), FRF_KEEP(trace_done),
#endif
};
#undef FRF_KEEP
#define FRF_KEEP_N (sizeof(frf_keep)/sizeof(frf_keep[0]))

static uint32_t frf_state_hash(const uint8_t *p,size_t n)
{
    uint32_t h=2166136261u;
    for(size_t i=0;i<n;i++) h=(h^p[i])*16777619u;
    return h;
}
static uint32_t frf_state_layout(void)
{
    /* Detect different compile configurations even with equal total size. */
    uint32_t h=(uint32_t)sizeof(struct aga);
    for(size_t i=0;i<FRF_KEEP_N;i++) {
        h=(h^(uint32_t)frf_keep[i].off)*16777619u;
        h=(h^(uint32_t)frf_keep[i].len)*16777619u;
    }
    return h;
}
size_t aga_state_size(void)
{
    return sizeof(struct frf_state_header)+sizeof(struct aga);
}
int aga_state_save(const aga_t *a,void *dst,size_t bytes)
{
    if(!a||!dst||bytes!=aga_state_size())return 0;
    uint8_t *p=(uint8_t*)dst+sizeof(struct frf_state_header);
    /* Segment copy avoids even reading beam_word non-atomically. */
    size_t pos=0;
    for(size_t i=0;i<FRF_KEEP_N;i++){
        const struct frf_state_span *s=&frf_keep[i];
        memcpy(p+pos,(const uint8_t*)a+pos,s->off-pos);
        memset(p+s->off,0,s->len);
        pos=s->off+s->len;
    }
    memcpy(p+pos,(const uint8_t*)a+pos,sizeof(struct aga)-pos);
    struct frf_state_header h={FRF_STATE_MAGIC,FRF_STATE_VERSION,
        sizeof(struct aga),a->chipmask,frf_state_hash(p,sizeof(struct aga)),
        frf_state_layout()};
    memcpy(dst,&h,sizeof h);
    return 1;
}
int aga_state_validate(const aga_t *a,const void *src,size_t bytes)
{
    if(!a||!src||bytes!=aga_state_size())return 0;
    struct frf_state_header h;
    memcpy(&h,src,sizeof h);
    if(h.magic!=FRF_STATE_MAGIC||h.version!=FRF_STATE_VERSION||
        h.payload_bytes!=sizeof(struct aga)||h.chipmask!=a->chipmask||
        h.layout!=frf_state_layout())return 0;
    const uint8_t *p=(const uint8_t*)src+sizeof h;
    if(h.checksum!=frf_state_hash(p,sizeof(struct aga)))return 0;
    for(size_t i=0;i<FRF_KEEP_N;i++)
        for(size_t j=0;j<frf_keep[i].len;j++)
            if(p[frf_keep[i].off+j])return 0;
    return 1;
}
int aga_state_load(aga_t *a,const void *src,size_t bytes)
{
    if(!aga_state_validate(a,src,bytes))return 0;
    const uint8_t *p=(const uint8_t*)src+sizeof(struct frf_state_header);
    size_t pos=0;
    for(size_t i=0;i<FRF_KEEP_N;i++){
        const struct frf_state_span *s=&frf_keep[i];
        memcpy((uint8_t*)a+pos,p+pos,s->off-pos);
        pos=s->off+s->len;
    }
    memcpy((uint8_t*)a+pos,p+pos,sizeof(struct aga)-pos);
    a->bright_dirty=1;
    beam_publish(a);
    a->ipl=-1;
    aga_update_ipl(a);
    return 1;
}
uint16_t aga_state_intena(const aga_t *a)
{
    return a ? a->intena : 0;
}

/* The live HVS port preserves external page ownership. Do not rewind an
 * interlaced image or unfinished wall-timed blit until those have their
 * own host-side state. The normal core serializer still supports them. */
int aga_state_live_ready(const aga_t *a)
{
    return a&&a->cfg.render&&!a->weave_now&&!a->weave_done&&!a->frame_skip&&
           !aga_blit_pending((aga_t*)a);
}
int aga_state_live_compatible(const aga_t *a,const void *src,size_t bytes)
{
    if(!aga_state_live_ready(a)||!aga_state_validate(a,src,bytes))return 0;
    const uint8_t *p=(const uint8_t*)src+sizeof(struct frf_state_header);
    int now,done,skip,render;
    uint32_t irq;
    memcpy(&now,p+offsetof(struct aga,weave_now),sizeof now);
    memcpy(&done,p+offsetof(struct aga,weave_done),sizeof done);
    memcpy(&skip,p+offsetof(struct aga,frame_skip),sizeof skip);
    memcpy(&render,p+offsetof(struct aga,cfg)+offsetof(aga_config_t,render),sizeof render);
    memcpy(&irq,p+offsetof(struct aga,blt)+offsetof(blitter_t,irq_cck),sizeof irq);
    return !now&&!done&&!skip&&render&&!irq;
}
