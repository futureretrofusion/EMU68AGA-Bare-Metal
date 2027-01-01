/*
    Copyright © 2019-2025 Michal Schulz <michal.schulz@gmx.de>
    https://github.com/michalsc

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include <M68k.h>
#ifdef FRF_SNAP_DEV_CAPTURE
#include <string.h>
#include "frf_snap_dispatch.h"
#endif
#include <cache.h>
#include <support.h>
#include <config.h>
#include "globals.h"
#ifdef PISTORM_CLASSIC
#define PS_PROTOCOL_IMPL
#include "pistorm/ps_protocol.h"
#endif

#ifdef AGA_PISTORM
extern int aga_mode;
#define FRF_PHYSICAL_IPL_ALLOWED() (!aga_mode)
#else
#define FRF_PHYSICAL_IPL_ALLOWED() 1
#endif

register uint32_t PC __asm__("w18");
register void (*ARMCode)() __asm__("x12");
extern struct M68KState *__m68k_state;

static inline uint32_t getLastPC()
{
    uint32_t lastPC;
    __asm__ volatile("mov %w0, "CTX_LAST_PC_ASM"":"=r"(lastPC));
    return lastPC;
}

static inline struct M68KState *getCTX()
{
    struct M68KState *ctx;
    __asm__ volatile("mov %0, "CTX_POINTER_ASM:"=r"(ctx));
    return ctx;
}

static inline uint32_t getSR()
{
    uint32_t sr;
    __asm__ volatile("umov %w0, "REG_SR_ASM:"=r"(sr));
    return sr;
}

static inline void setLastPC(uint32_t pc)
{
    __asm__ volatile("mov "CTX_LAST_PC_ASM", %w0": :"r"(pc));
}

static inline void setSR(uint32_t sr)
{
    __asm__ volatile("mov "REG_SR_ASM", %w0": :"r"(sr));
}

extern struct List ICache[EMU68_HASHSIZE];
void M68K_LoadContext(struct M68KState *ctx);
void M68K_SaveContext(struct M68KState *ctx);
void LRU_InvalidateAll(void);
#ifdef FRF_VIRTUAL_AGA
extern int frf_vcia_guest_soft_reset_take(void);
extern void frf_vcia_guest_soft_reset_hardware(void);
/* True guest restart, not aga_reboot(): Kickstart reset vectors, new 68k
 * exception state, ROM overlay, CIA/AGA reset, preserved RAM + ADF media.
 * This must be invoked at a JIT block boundary on the guest CPU core. */
#include "frf_kick.h"
/* Timing settings of WHDLoad-Wrapper (JITCTRL, JITCTRL2): BW or SC on, or an
 * ICNT of 1 to 15. They ask for a machine as slow as the A1200's bus. */
static uint32_t frf_jit_default[3];
static uint32_t frf_jit_known;
static void frf_pace_update(const struct M68KState *c)
{
    extern void frf_pace_set(int w, int blit);
    if (!frf_jit_known) return;
    const uint32_t n = (c->JIT_CONTROL >> JCCB_INSN_DEPTH) & JCCB_INSN_DEPTH_MASK;
    const uint32_t d = (frf_jit_default[0] >> JCCB_INSN_DEPTH) & JCCB_INSN_DEPTH_MASK;
    const int slow = ((c->JIT_CONTROL2 & ~frf_jit_default[1]) & (JC2F_BLITWAIT | JC2F_CHIP_SLOWDOWN)) != 0 ||
                     (n && n < 16u && n != d);
    frf_pace_set(slow, (c->JIT_CONTROL2 & JC2F_BLITWAIT) != 0);
}
static void frf_68k_warm_reset(struct M68KState *ctx)
{
    extern void PPC_PauseForReset(void), PPC_ResumeAfterReset(void);
    PPC_PauseForReset();                       /* it uses the RAM this reset hands back */
    { extern void frf_ppc_apply(void); frf_ppc_apply(); }
    M68K_SaveContext(ctx);
    if (frf_jit_known) {                       /* a game left by reset never undoes its settings */
        ctx->JIT_CONTROL = frf_jit_default[0];
        ctx->JIT_CONTROL2 = frf_jit_default[1];
        ctx->JIT_SOFTFLUSH_THRESH = frf_jit_default[2];
        frf_pace_update(ctx);
    }
    extern int frf_machine_apply(void);
    if (frf_kick_reset() | frf_machine_apply()) {
        extern void aga_forget_execbase(void);
        aga_forget_execbase();                 /* the new ROM must not go on with the old one's system */
    }
    { extern void frf_usb_owner_apply(void); frf_usb_owner_apply(); }
    frf_vcia_guest_soft_reset_hardware();
    uintptr_t vector_base;
    __asm__ volatile("mov %0, xzr" : "=r"(vector_base));
    const volatile uint32_t *vectors=(const volatile uint32_t *)vector_base;
    /* The ROM overlay is now active at zero; these are big-endian longwords. */
    uint32_t ssp=BE32(vectors[0]), pc=BE32(vectors[1]);
    for(int i=0;i<8;i++){ctx->D[i].u32=0; ctx->A[i].u32=0;}
    ctx->USP.u32=0; ctx->MSP.u32=0;
    ctx->ISP.u32=BE32(ssp);
    ctx->PC=BE32(pc);
    ctx->SR=BE16(SR_S|SR_IPL);
    ctx->VBR=0;ctx->CACR=0;
    ctx->SFC=0;ctx->DFC=0;
    ctx->TCR=0;ctx->URP=0;ctx->SRP=0;ctx->MMUSR=0;
    ctx->ITT0=0;ctx->ITT1=0;ctx->DTT0=0;ctx->DTT1=0;
    ctx->FPSR=0;ctx->FPIAR=0;ctx->FPCR=0;
    ctx->INT64=0;
    PPC_ResumeAfterReset();
    /* Kickstart reruns Autoconfig after a warm restart. */
    extern struct ExpansionBoard *__boards_start;
    extern struct ExpansionBoard **board;
    extern int board_idx;
    board=&__boards_start;board_idx=0;
    ctx->JIT_EPOCH = JIT_EPOCH_NEXT_UNITS(ctx->JIT_EPOCH);
    LRU_InvalidateAll();
    cache_invalidate_all(ICACHE);
    setLastPC(~0u);
    M68K_LoadContext(ctx);
    kprintf("[FRF] Guest Amiga soft reset: ROM PC=%08x SSP=%08x (Pi stays up)\n",pc,ssp);
}
#endif


struct Entry {
    uintptr_t m68k;
    uint32_t *arm;
};

struct Entry    LRU_cache[EMU68_LRU_WAY_COUNT * EMU68_LRU_SET_COUNT] __attribute__((aligned(64)));
uint32_t        LRU_alloc[EMU68_LRU_SET_COUNT];

#define ADDR_2_SET(addr) (((addr) >> 4) % EMU68_LRU_SET_COUNT)
#define BIT_MASK (((1ULL << EMU68_LRU_WAY_COUNT) - 1) << (32 - EMU68_LRU_WAY_COUNT))

uint32_t *LRU_FindBlock(uint32_t address)
{
    const uint32_t set = ADDR_2_SET(address);
    struct Entry *e = &LRU_cache[set * EMU68_LRU_WAY_COUNT];
    uint32_t mask = 0x80000000;
    
    for (int i=0; i < EMU68_LRU_WAY_COUNT; i++, mask >>= 1)
    {
        if (likely(e[i].m68k == address))
        {
            /* Tell CPU we are going to execute the code soon, give it time to prefetch eventually */
            asm volatile ("prfm plil1keep, [%0]"::"r"(e[i].arm));

            uint32_t current = LRU_alloc[set] & ~mask; 
            if (current >> (32 - EMU68_LRU_WAY_COUNT) == 0) current = ~mask;
            LRU_alloc[set] = current;
            
            return e[i].arm;
        }
    }

    return NULL;
}

void LRU_MarkForVerify(uint32_t *addr)
{
    for (int i = 0; i < EMU68_LRU_SET_COUNT * EMU68_LRU_WAY_COUNT; i++)
    {
        if (LRU_cache[i].arm == addr)
        {
            uintptr_t e = (uintptr_t)addr;
            e &= 0x00ffffffffffffffULL;
            e |= 0xaa00000000000000ULL;
            LRU_cache[i].arm = (uint32_t *)e;
            break;
        }
    }
}

void LRU_InvalidateByARMAddress(uint32_t *addr)
{
    for (int i = 0; i < EMU68_LRU_SET_COUNT * EMU68_LRU_WAY_COUNT; i++)
    {
        if (LRU_cache[i].arm == addr)
        {
            const uint32_t set = i / EMU68_LRU_WAY_COUNT;
            const uint32_t way = i % EMU68_LRU_WAY_COUNT;

            LRU_cache[i].arm = (void*)0;
            LRU_cache[i].m68k = 0xffffffff;
            
            LRU_alloc[set] |= (0x80000000 >> way);
            break;
        }
    }
}

void LRU_InvalidateByM68kAddress(uint32_t addr)
{
    const uint32_t set = ADDR_2_SET(addr);
    struct Entry *e = &LRU_cache[set * EMU68_LRU_WAY_COUNT];

    for (int i = 0; i < EMU68_LRU_WAY_COUNT; i++)
    {
        if (e[i].m68k == addr)
        {
            e[i].arm= (void*)0;
            e[i].m68k = 0xffffffff;
            LRU_alloc[set] |= (0x80000000 >> i);
            break;
        }
    }
}

void LRU_InvalidateAll()
{
    for (int i = 0; i < EMU68_LRU_SET_COUNT * EMU68_LRU_WAY_COUNT; i++)
    {
        LRU_cache[i].m68k = 0xffffffff;
        LRU_cache[i].arm = (void*)0;
    }

    for (int i = 0; i < EMU68_LRU_SET_COUNT; i++)
    {
        LRU_alloc[i] = 0xffffffff;
    }
}

void LRU_InsertBlock(struct M68KTranslationUnit *unit)
{
    const uint32_t set = ADDR_2_SET(unit->mt_M68kAddress);
    struct Entry *e = &LRU_cache[set * EMU68_LRU_WAY_COUNT];
    int loc = __builtin_clz(LRU_alloc[set]);
    uint32_t mask = 0x80000000 >> loc;

    // Insert new entry
    e[loc].m68k = unit->mt_M68kAddress;
    e[loc].arm = unit->mt_HostEntryPoint;

    // Touch the last used
    uint32_t current = LRU_alloc[set] & ~mask; 
    if (current >> (32 - EMU68_LRU_WAY_COUNT) == 0) current = ~mask;
    LRU_alloc[set] = current;
}

static inline uint32_t * FindUnitQuick()
{
#if EMU68_USE_LRU
    uint32_t *code = LRU_FindBlock(PC);

    if (likely(code != NULL))
        return code;
#endif

    union {
        struct Node * node;
        struct M68KTranslationUnit * unit;
    } un;

    union {
        struct {
            uint32_t    mt_Epoch;           /* 16: 2 x 4 bytes - first 32-bit epoch incremented after every cache flush */
            uint32_t    mt_M68kAddress;     /*                   followed by 32-bit m68k entry address */
        };
        uint64_t        mt_Key;             /*     1 x 8 bytes - match key, the two above combined */
    } u;

    u.mt_Epoch = JIT_EPOCH_UNITS(__m68k_state->JIT_EPOCH);
    u.mt_M68kAddress = PC;

    uint64_t key = u.mt_Key;

    /* Perform search */
    uint32_t hash = (PC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
    struct List *bucket = &ICache[hash];

    /* Go through the list of translated units */
    ForeachNode(bucket, un.node)
    {
        /* Check if unit is found */
        if (un.unit->mt_Key == key)
        {
            /* Tell CPU we are going to execute the code soon, give it time to prefetch eventually */
            asm volatile ("prfm plil1keep, [%0]"::"r"(un.unit->mt_HostEntryPoint));

#if EMU68_USE_LRU
            LRU_InsertBlock(un.unit);
#endif
            return un.unit->mt_HostEntryPoint;
        }
    }

    return NULL;
}

static inline struct M68KTranslationUnit *FindUnit()
{
    union {
        struct Node * node;
        struct M68KTranslationUnit * unit;
    } un;

    /* Perform search */
    uint32_t hash = (PC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
    struct List *bucket = &ICache[hash];

    /* Go through the list of translated units */
    ForeachNode(bucket, un.node)
    {
        /* Check if unit is found */
        if (un.unit->mt_M68kAddress == PC)
        {
#if EMU68_USE_LRU
            LRU_InsertBlock(un.unit);
#endif
            return un.unit;
        }
    }

    return NULL;
}

static inline struct M68KTranslationUnit *FindUnitNoLRU()
{
    union {
        struct Node * node;
        struct M68KTranslationUnit * unit;
    } un;

    /* Perform search */
    uint32_t hash = (PC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
    struct List *bucket = &ICache[hash];

    /* Go through the list of translated units */
    ForeachNode(bucket, un.node)
    {
        /* Check if unit is found */
        if (un.unit->mt_M68kAddress == PC)
        {
            return un.unit;
        }
    }

    return NULL;
}

#ifdef PISTORM_ANY_MODEL
extern struct INT_shadow { uint16_t INTENA, INTREQ; uint8_t ARMPending; } INT_shadow;   /* vectors.c */
#endif

#ifdef PISTORM_CLASSIC

extern volatile unsigned char bus_lock;

#ifdef AGA_PISTORM
/* the chipset core hammers the bus too (ps_classic_protocol.c), so this
   status read takes the bus lock like every other transaction. */
extern void ps_bus_acquire(void);
extern void ps_bus_release(void);
#endif
static inline int GetIPLLevel()
{
    volatile uint32_t *gpio = (void *)0xf2200000;

#ifdef AGA_PISTORM
    ps_bus_acquire();
#endif
    *(gpio + 7) = LE32(REG_STATUS << PIN_A0);
    *(gpio + 7) = LE32(1 << PIN_RD);
    *(gpio + 7) = LE32(1 << PIN_RD);
    *(gpio + 7) = LE32(1 << PIN_RD);
    *(gpio + 7) = LE32(1 << PIN_RD);

    unsigned int value = LE32(*(gpio + 13));

    *(gpio + 10) = LE32(0xffffec);
#ifdef AGA_PISTORM
    ps_bus_release();
#endif

    return (value >> 21) & 7;
}

#else
static inline int GetIPLLevel() { return 0; }
#endif

#ifdef AGA_PISTORM
/* one tick per translation unit executed: the only straight answer to "is
   the 68k still running?". INSN_COUNT sits in a register while code runs and
   says nothing until the context is saved. */
volatile uint32_t emu68_loop_ticks;
/* the last interrupt check: the level the loop worked out and the mask in the
   68k's live status register it compared against. A machine that won't take
   an interrupt tells you why here - level too low, or the mask is higher than
   anyone thought. */
volatile uint32_t emu68_last_irq_check;
uint32_t emu68_get_irq_check(void) { return emu68_last_irq_check; }
uint32_t emu68_get_loop_ticks(void) { return emu68_loop_ticks; }
#endif

#ifdef FRF_SNAP_DEV_CAPTURE
/* A7 can point just past a block; the next push must land inside it. */
static int frf_snap_stack_owned(uint32_t a){return !(a&1u)&&a>=2u&&frf_snap_cpu_owned(a-2u);}
/* The game's own code, on its own stack: not WHDLoad's and not AmigaOS'. A
   WHDLoad game runs in user mode as a rule. */
int frf_snap_cpu_save_check(const void *ctx,size_t bytes)
{
    const struct M68KState *c=ctx;
    return bytes==offsetof(struct M68KState,INTF)&&!(c->PC&1u)&&frf_snap_cpu_owned(c->PC)&&
           (!(c->SR&SR_S)||frf_snap_stack_owned(c->A[7].u32))&&
           !c->INTF.RESET&&!c->INTF.ARM_err&&!c->INTF.PPC;
}
int frf_snap_cpu_load_merge(void *live,const void *saved,size_t bytes)
{
    struct M68KState *c=live;
    struct M68KState v;
    if(bytes!=offsetof(struct M68KState,INTF))return 0;
    memcpy(&v,saved,bytes);
    /* Never the MMU setup, it belongs to this kernel and WHDLoad */
    v.TCR=c->TCR;v.URP=c->URP;v.SRP=c->SRP;v.MMUSR=c->MMUSR;
    v.ITT0=c->ITT0;v.ITT1=c->ITT1;v.DTT0=c->DTT0;v.DTT1=c->DTT1;
    /* Vectors and an idle supervisor stack in WHDLoad's memory: where this
       run of WHDLoad has them, not where the one that saved had */
    if(v.VBR&&!frf_snap_cpu_owned(v.VBR))v.VBR=c->VBR;
    if(!frf_snap_stack_owned(v.ISP.u32)&&v.ISP.u32!=c->ISP.u32){
        if(c->SR&SR_S)return 0;                 /* its depth is unknown now */
        v.ISP=c->ISP;
    }
    if(!frf_snap_stack_owned(v.MSP.u32))v.MSP=c->MSP;
    memcpy(c,&v,bytes);
    return 1;
}
void frf_snap_jit_reset(void)
{
    /* Same mechanism as the native 68k instruction cache flush. Epoch
       invalidates quick lookups; existing translations must pass CRC. */
    cache_invalidate_all(ICACHE);
    LRU_InvalidateAll();
    __m68k_state->JIT_EPOCH = JIT_EPOCH_NEXT_UNITS(__m68k_state->JIT_EPOCH);
    setLastPC(~0u);
    __asm__ volatile("dsb ish; isb" ::: "memory");
}
#endif
/*
    Exit chaining (upstream 088b342, Tinic Uro; AGA-STORM preveo na ovu petlju).
    Chained izlaz koji još nije povezan vraća se s adresom svog slota u x12
    (izvršni alias JIT cachea). Petlja povezuje taj slot s unitom koji
    izvodi sljedeći, ako se epoch u međuvremenu nije promijenio i unit je onaj za
    cilj slota. Prihvaćaju se samo slotovi unutar JIT cachea.
*/
static uint32_t frf_brake_ips;
static struct ChainSlot *chain_slot;
static uint64_t chain_epoch;

static inline struct ChainSlot *GetChainSlot(uintptr_t addr)
{
    const uintptr_t exec_bit = 0x0000001000000000ULL;
    const uintptr_t offset = addr - ((uintptr_t)globals.m68k_jit_virt_base | exec_bit);

    if (offset < __m68k_state->JIT_CACHE_TOTAL)
        return (struct ChainSlot *)(addr & ~exec_bit);

    return NULL;
}

/* Unit za PC ide u tablicu moving exitsa (EMIT_MovingJump). Bez mems-eta ovdje:
      samo su x0-x11 slobodni u ovom fileu. */
static inline void JumpCacheAdd(struct M68KState *ctx, uint32_t *code)
{
    if (unlikely(ctx->JIT_JC_EPOCH != ctx->JIT_EPOCH))
    {
        uint64_t *p = &ctx->JIT_JC[0].jc_PC;
        uint64_t *end = p + 2 * (1 << JIT_JC_BITS);

        /* neparan, pa nijedan PC nije jednak njemu */
        do {
            __asm__ volatile("stp %1, %1, [%0], #16" : "+r"(p) : "r"(~0ULL) : "memory");
        } while (p != end);

        ctx->JIT_JC_EPOCH = ctx->JIT_EPOCH;
    }

    const uint32_t i = JIT_JC_INDEX((uint32_t)PC);

    ctx->JIT_JC[i].jc_PC = (uint32_t)PC;
    ctx->JIT_JC[i].jc_Entry = (uintptr_t)code;
}

/* x12 drži entry point unita koji se vrti, PC njegovu m68k adresu */
static inline void RunUnitChained(struct M68KState *ctx)
{
    if (chain_slot != NULL && !frf_brake_ips && chain_epoch == ctx->JIT_EPOCH && chain_slot->cs_M68kAddress == PC)
    {
        chain_slot->cs_HostEntry = (uintptr_t)ARMCode;
        chain_slot->cs_Epoch = chain_epoch;
    }
    chain_slot = NULL;

    uintptr_t entry = (uintptr_t)ARMCode;

    ARMCode();

    if ((uintptr_t)ARMCode != entry)
    {
        /* x12 je sada slot, ne entry point: shortcut "isti PC kao prošli put"
           ne smije ga zvati, a ni x12 postavljen na 0 nije slot */
        setLastPC(~0);
        if (ARMCode != NULL)
        {
            chain_slot = GetChainSlot((uintptr_t)ARMCode);
            chain_epoch = ctx->JIT_EPOCH;
        }
    }
}

#ifdef FRF_VIRTUAL_AGA
static void __attribute__((noinline)) frf_main_service(struct M68KState *ctx, int irq_taken)
{
    __atomic_store_n(&ctx->INTF.SNAP, (uint8_t)0, __ATOMIC_SEQ_CST);
    { extern void frf_pause_wait(void); frf_pause_wait(); }
    if (frf_vcia_guest_soft_reset_take()) {
        frf_68k_warm_reset(ctx);
        return;
    }
    M68K_SaveContext(ctx);
    frf_pace_update(ctx);
    /* The request woke a 68k asleep in STOP, and no interrupt came: back onto
       the STOP, or the game would run past it. */
    if (!irq_taken && (ctx->SR & SR_S) && ctx->PC >= 4 && !(ctx->PC & 1)) {
        const volatile uint16_t *op = (const volatile uint16_t *)(uintptr_t)(ctx->PC - 4);
        if (op[0] == 0x4e72 && ((op[1] ^ ctx->SR) & 0xf71f) == 0) ctx->PC -= 4;
    }
#ifdef FRF_SNAP_DEV_CAPTURE
    frf_game_service(ctx->PC);
    unsigned op = frf_snap_take_request();
    if (op) (void)frf_snap_capture_dispatch(ctx, offsetof(struct M68KState, INTF), ctx->PC, op);
    if (op) frf_pace_update(ctx);               /* a loaded state brings its own settings */
#endif
    M68K_LoadContext(ctx);
    setLastPC(~0u);
}
#endif

/* Something is pending (INT64): take the interrupt if the 68k lets it in.
   For the JIT between two units and for the interpreter between two
   instructions. Returns 1 when the handler is next. */
static __attribute__((noinline)) int frf_take_irq(struct M68KState *ctx)
{
    uint32_t SR, SRcopy;
    int level = 0;
    uint32_t vector;
    uint32_t vbr;
    int irq_taken = 0;

    /* Find out requested IPL level based on ARM state and real IPL line */
    if (ctx->INTF.ARM_err)
    {
        level = 7;
        ctx->INTF.ARM_err = 0;
    }
    else
    {
        /* Assert one of external interrupts if ARM or PPC flag was active */
        if (ctx->INTF.ARM)
        {
            level = 6;
        }
        else if (ctx->INTF.PPC)
        {
            /* PORTS samo dok ga INTENA propušta, kako bi chipset i radio; ostaje
                                      latched i dolazi nakon Enable() (upstream 143f054) */
#ifdef FRF_VIRTUAL_AGA
            /* our chipset's own INTENA, whatever width it was written with */
            extern uint16_t aga_glue_peek_state(int which);
            if ((aga_glue_peek_state(1) & 0x4008) == 0x4008)
#elif defined(PISTORM_ANY_MODEL)
            if ((INT_shadow.INTENA & 0x4008) == 0x4008)
#endif
                level = 2;
#if defined(AGA_PISTORM) && defined(PISTORM_ANY_MODEL) && !defined(FRF_VIRTUAL_AGA)
            /* AGA-STORM: do tada izvan INT64, ili svaki unit prolazi ovuda */
            else
            {
                extern void aga_ppc_irq_park(void);
                aga_ppc_irq_park();
            }
#endif
        }

        /* Now, if Higher-level interrupt was coming from Paula, report it */
#if defined(PISTORM)
        /* On PiStorm32 IPL level is obtained by second CPU core from the GPIO directly */
        if (FRF_PHYSICAL_IPL_ALLOWED() && ctx->INTF.IPL > level)
        {
            level = ctx->INTF.IPL;
        }
#else
        /* On classic pistorm we need to obtain IPL from PiStorm status register */
        if (FRF_PHYSICAL_IPL_ALLOWED() && ctx->INTF.IPL)
        {
            int ipl_level;

#if PISTORM_WRITE_BUFFER
            while(__atomic_test_and_set(&bus_lock, __ATOMIC_ACQUIRE)) { __asm__ volatile("yield"); }
#endif

            ipl_level = GetIPLLevel();

#if PISTORM_WRITE_BUFFER
            __atomic_clear(&bus_lock, __ATOMIC_RELEASE);
#endif
            /* Obtained IPL level higher than until now detected? */
            if (ipl_level > level)
            {
                level = ipl_level;
            }
        }           
#endif
    }

#ifdef AGA_PISTORM
    /* Virtualna Paula (AGA-STORM) */
    int aga_from_virtual = 0;
    if (ctx->INTF.AGA > level) {
        level = ctx->INTF.AGA;
        aga_from_virtual = 1;
    }
#endif

    /* Get SR and test the IPL mask value */
    SR = getSR();

    int IPL_mask = (SR & SR_IPL) >> SRB_IPL;
#ifdef AGA_PISTORM
    emu68_last_irq_check = ((uint32_t)level << 16) | ((uint32_t)IPL_mask << 8)
                         | (uint32_t)(ctx->INTF.AGA & 0xFF);
#endif

    /* Any unmasked interrupts? Proceess them */
    if (level == 7 || level > IPL_mask)
    {
        register uint64_t sp __asm__("r29");
#ifdef AGA_PISTORM
        {
            extern void aga_diag_irq(int level, int from_virtual);
            extern void aga_diag_pc_sample(uint32_t pc);
            aga_diag_irq(level, aga_from_virtual);
            /* PC is about to be pushed onto the exception frame below
               - the one real sample of where the 68k is. */
            aga_diag_pc_sample((uint32_t)PC);
        }
#endif

        if (likely((SR & SR_S) == 0))
        {
            /* If we are not yet in supervisor mode, the USP needs to be updated */
            __asm__ volatile("mov "REG_USP_ASM", %w0": :"r"(sp));

            /* Load eiter ISP or MSP */
            if (unlikely((SR & SR_M) != 0))
            {
                __asm__ volatile("mov %w0, "REG_MSP_ASM:"=r"(sp));
            }
            else
            {
                __asm__ volatile("mov %w0, "REG_ISP_ASM:"=r"(sp));
            }
        }
        
        SRcopy = SR;
        /* Swap C and V flags in the copy */
        if ((SRcopy & 3) != 0 && (SRcopy & 3) != 3)
        SRcopy ^= 3;
        vector = 0x60 + (level << 2);

        /* Set supervisor mode */
        SR |= SR_S;

        /* Clear Trace mode */
        SR &= ~(SR_T0 | SR_T1);

        /* Insert current level into SR */
        SR &= ~SR_IPL;
        SR |= ((level & 7) << SRB_IPL);

        /* Push exception frame */
        __asm__ volatile("strh %w1, [%0, #-8]!":"=r"(sp):"r"(SRcopy),"0"(sp));
        __asm__ volatile("str %w1, [%0, #2]": :"r"(sp),"r"(PC));
        __asm__ volatile("strh %w1, [%0, #6]": :"r"(sp),"r"(vector));

        /* Set SR */
        setSR(SR);

        /* Get VBR */
        vbr = ctx->VBR;

        /* Load PC */
        __asm__ volatile("ldr %w0, [%1, %2]":"=r"(PC):"r"(vbr),"r"(vector)); 
        irq_taken = 1;
    }
    return irq_taken;
}

/*
    CPU mode. The interpreter is Emu68's own (1_1_wip, src/interp): one 68k
    instruction at a time straight from memory, so code that changes itself,
    counts on the cache being off or traces itself behaves; and it is many
    times slower than the JIT. 0 = never, 1 = while the 68k has its instruction
    cache off or trace on, 2 = always.
*/
volatile uint8_t frf_cpu_interpreter;
static uint32_t frf_brake_ips;          /* 0 = flat out; the 68k core's copy */
static uint32_t frf_brake_ticks;        /* CNTVCT ticks per instruction, 16.16 */
static uint64_t frf_brake_free;         /* when the instructions run so far are paid for */
static uint32_t frf_brake_count;
volatile uint32_t frf_cpu_speed_ips;    /* wanted, instructions per second */

extern void M68K_RaiseTraceException(uint32_t address);
extern void M68K_RaiseUnalignedPCException(void);

static inline uint64_t cntvct(void) { uint64_t v; __asm__ volatile("isb; mrs %0, CNTVCT_EL0" : "=r"(v)); return v; }

/* Speed limit. Instructions are paid for in time: whoever is ahead waits, but
   an interrupt the 68k would take now does not wait with it. */
static __attribute__((noinline)) void frf_brake(struct M68KState *ctx)
{
    uint32_t want = frf_cpu_speed_ips, count, sr;
    __asm__ volatile("mov %w0, v20.s[0]" : "=r"(count));
    if (unlikely(want != frf_brake_ips)) {
        uint64_t f;
        __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
        frf_brake_ips = want;
        frf_brake_ticks = want ? (uint32_t)(((f << 16) + want / 2) / want) : 0;
        frf_brake_count = count;
        frf_brake_free = cntvct() << 16;
        ctx->JIT_EPOCH++;               /* every link between units is off */
        chain_slot = NULL;
        setLastPC(~0u);
        if (!want) return;
    }
    uint32_t ran = count - frf_brake_count;
    if (!ran) return;
    frf_brake_count = count;
    uint64_t now = cntvct() << 16;
    /* time lost elsewhere is not made up for: at most a scanline of it */
    if ((int64_t)(now - frf_brake_free) > ((int64_t)1200 << 16)) frf_brake_free = now - ((uint64_t)1200 << 16);
    frf_brake_free += (uint64_t)ran * frf_brake_ticks;
    /* and what a STOP or a handler left owing is never more than 1 ms */
    if ((int64_t)(frf_brake_free - now) > ((int64_t)19200 << 16)) frf_brake_free = now + ((uint64_t)19200 << 16);
    while ((int64_t)(frf_brake_free - now) > 0) {
        if (ctx->INT64) {
            sr = getSR();
            if (ctx->INTF.SNAP || ctx->INTF.ARM_err ||
                ctx->INTF.AGA > ((sr & SR_IPL) >> SRB_IPL)) return;
        }
        now = cntvct() << 16;
    }
}

/* One instruction. The table has a handler for every opcode word; the asm
   keeps gcc from shuffling the 68k registers about. */
#define INTERPRET_ONE() do { \
        uint32_t opcode_; void (*code_)(uint32_t); \
        __asm__ volatile("ldrh %w0, [%2]\n\tldr %1, [%3, %w0, uxtw #3]" \
                         : "=&r"(opcode_), "=&r"(code_) : "r"((uint64_t)PC), "r"(ARMCode) : "memory"); \
        code_(opcode_); \
        __asm__ volatile("mov x0, #1\n\tfmov d0, x0\n\tadd v20.2d, v20.2d, v0.2d" ::: "x0", "v0"); \
    } while (0)

/* Until x12 is cleared (a write to CACR, a request from the menu) or the 68k
   leaves the state that wants it. */
static __attribute__((noinline)) void frf_interpret(struct M68KState *ctx, int only_trace)
{
    extern INTERPRET_Function __interpreter_jumptable_start;
    ARMCode = (void *)&__interpreter_jumptable_start;

    do {
#ifdef AGA_PISTORM
        emu68_loop_ticks++;
#endif
        if (unlikely(PC & 1)) {
            M68K_RaiseUnalignedPCException();
            continue;
        }
        if (likely((getSR() & (SR_T0 | SR_T1)) == 0)) {
            if (only_trace) break;
            INTERPRET_ONE();
        } else {
            uint32_t at = PC;
            globals.trace_branch_flag = false;
            INTERPRET_ONE();
            /* as upstream: by the bits the instruction leaves behind, so the one
               that turns tracing off is not traced itself */
            uint32_t t = getSR() & (SR_T0 | SR_T1);
            if (t == SR_T1 || (t == SR_T0 && globals.trace_branch_flag)) {
                M68K_RaiseTraceException(at);
                continue;               /* the interrupt waits one instruction */
            }
        }
        if (unlikely(frf_brake_ips | frf_cpu_speed_ips)) frf_brake(ctx);
        if (unlikely(ctx->INT64 != 0)) {
            int irq_taken = frf_take_irq(ctx);
#ifdef FRF_VIRTUAL_AGA
            if (unlikely(ctx->INTF.SNAP)) {
                frf_main_service(ctx, irq_taken);
                break;
            }
#endif
            (void)irq_taken;
        }
    } while (likely(ARMCode != NULL));

    /* The JIT never saw what was written meanwhile: its units have to pass
       the checksum again */
    LRU_InvalidateAll();
    ctx->JIT_EPOCH = JIT_EPOCH_NEXT_UNITS(ctx->JIT_EPOCH);
    chain_slot = NULL;
    setLastPC(~0u);
}

void MainLoop()
{
    uint32_t LastPC;
    struct M68KState *ctx = getCTX();

#ifdef FRF_VIRTUAL_AGA
    if (!frf_jit_known) {
        frf_jit_default[0] = ctx->JIT_CONTROL;
        frf_jit_default[1] = ctx->JIT_CONTROL2;
        frf_jit_default[2] = ctx->JIT_SOFTFLUSH_THRESH;
        frf_jit_known = 1;
    }
#endif
    LRU_InvalidateAll();
    ctx->JIT_JC_EPOCH = CHAIN_EPOCH_NONE;

    M68K_LoadContext(ctx);

    __asm__ volatile("mov v28.d[0], xzr");

    /* The JIT loop is running forever */
    while(1)
    {   
#ifdef AGA_PISTORM
        emu68_loop_ticks++;
#endif
        /* Load m68k context and last used PC counter into temporary register */ 
        LastPC = getLastPC();
        ctx = getCTX();
#ifndef PISTORM_ANY_MODEL
        if (unlikely(PC == 0)) {
            M68K_SaveContext(ctx);
            return;
        }
#endif

        /* If (unlikely) there was interrupt pending, check if it needs to be processed */
        if (unlikely(ctx->INT64 != 0))
        {
            int irq_taken = frf_take_irq(ctx);
            (void)irq_taken;

#ifdef FRF_VIRTUAL_AGA
            /* At a translated-block boundary: the one place where the whole
               68k context is complete. Behind INT64, because a chain of
               blocks only comes back here when that is set. */
            if (unlikely(ctx->INTF.SNAP)) {
                frf_main_service(ctx, irq_taken);
                continue;
            }
#endif

            /* All interrupts masked or new PC loaded and stack swapped, continue with code execution */
        }

        /* Check if JIT cache is enabled */
        uint32_t cacr;
        __asm__ volatile("mov %w0, "REG_CACR_ASM:"=r"(cacr));

        if (unlikely(frf_brake_ips | frf_cpu_speed_ips)) frf_brake(ctx);
        /* JITCTRL bit 1 is Emu68 26.0's own switch, for programs: interpret while the instruction cache is off */
        if (unlikely(frf_cpu_interpreter || ((ctx->JIT_CONTROL & JCCF_INTERPRETER) && !(cacr & CACR_IE)))) {
            int trace = (getSR() & (SR_T0 | SR_T1)) != 0;
            if (frf_cpu_interpreter > 1 || trace || !(cacr & CACR_IE)) {
                frf_interpret(ctx, trace && frf_cpu_interpreter < 2 && (cacr & CACR_IE));
                continue;
            }
        }

        if (likely(cacr & CACR_IE))
        {
            /* The last PC is the same as currently set PC? */
            if (LastPC == PC)
            {
                /* Jump to the code now */
                RunUnitChained(ctx);
                continue;
            }
            else
            {
                /* Find unit in the hashtable based on the PC value */
                uint32_t *code = FindUnitQuick();

                /* Unit exists ? */
                if (code != NULL)
                {
                    /* Store m68k PC of corresponding ARM code in CTX_LAST_PC */
                    __asm__ volatile("mov "CTX_LAST_PC_ASM", %w0": :"r"(PC));

                    /* This is the case, load entry point into x12 */
                    ARMCode = (void*)code;
                    if (!frf_brake_ips) JumpCacheAdd(ctx, code);

                    RunUnitChained(ctx);

                    /* Go back to beginning of the loop */
                    continue;
                }

                /* If we are that far there was no JIT unit found */
                M68K_SaveContext(ctx);

                uint32_t copyPC = getCTX()->PC;

                /* Perform search without testing Epoch */
                struct M68KTranslationUnit __attribute__((may_alias)) *node = NULL;
                struct Node *n;
                uint32_t hash = (copyPC >> EMU68_HASHSHIFT) & EMU68_HASHMASK;
                struct List *bucket = &ICache[hash];

                /* Go through the list of translated units */
                ForeachNode(bucket, n)
                {
                    union {
                        struct Node *n;
                        struct M68KTranslationUnit *u;
                    } conv;

                    conv.n = n;
                    struct M68KTranslationUnit *u = conv.u;

                    /* Check if unit is found */
                    if (u->mt_M68kAddress == copyPC)
                    {
                        /* Node found, most likely Epoch broken */
                        node = M68K_VerifyUnit(u);
                        break;
                    }
                }

                if (node == NULL) {
                    /* Get the code. This never fails */
                    node = M68K_GetTranslationUnit((void*)(uintptr_t)copyPC);
                }

#if EMU68_USE_LRU
                LRU_InsertBlock(node);
#endif
                /* Load CPU context */
                M68K_LoadContext(getCTX());
                __asm__ volatile("mov "CTX_LAST_PC_ASM", %w0": :"r"(PC));
                /* Prepare ARM pointer in x12 and call it */
                ARMCode = node->mt_HostEntryPoint;
                RunUnitChained(ctx);
            }
        }
        else
        {
            struct M68KTranslationUnit *node = NULL;

            /* Uncached mode - reset LastPC */
            setLastPC(~0);

            /* Save context since C code will be called */
            M68K_SaveContext(ctx);

            /* Find the unit */
            node = FindUnitNoLRU();

            /* If node is found verify it */
            if (likely(node != NULL))
            {
                node = M68K_VerifyUnitCRC32(node);
            }
            /* If node was not found or invalidated, translate code */
            if (unlikely(node == NULL))
            {
                /* Get the code */
                node = M68K_GetTranslationUnit((uint16_t *)(uintptr_t)getCTX()->PC);
            }

            M68K_LoadContext(getCTX());
            /* Svaki unit se prije izvođenja ovdje verificira: nijedan chained izlaz to ne smije preskočiti */
            ctx->JIT_EPOCH++;
            chain_slot = NULL;
            ARMCode = node->mt_HostEntryPoint;
            ARMCode();
        }
    }
}

void M68kReportInterrupt(int irq)
{
    struct M68KState * ctx = getCTX();
    
    /* TODO - add more types (we have 8 slots in total) here */
    if (irq == 1) ctx->INTF.ARM = 1;
    else if (irq == 2) ctx->INTF.ARM_err = 1;
}


#ifdef AGA_PISTORM
/* AGA-STORM glue pomoćnici */
extern struct M68KState *__m68k_state;
void emu68_set_aga_ipl(int ipl)
{
    /* the sleeping core wakes on the event and RE-READS INT64. A plain store
       plus SEV can still be sitting in this core's store buffer when it does,
       and the event only fires when the level CHANGES - it parks for ever on
       a value it read too early. Machine stops dead, interrupt pending in
       memory that the 68k never fucking sees. Publish the level before the
       event. */
    __atomic_store_n(&__m68k_state->INTF.AGA, (uint8_t)ipl, __ATOMIC_RELEASE);
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("sev" ::: "memory");
}

/* Wanted from another core: the main loop, between two blocks. The event
   wakes a 68k asleep on STOP. */
void emu68_raise_snap(void)
{
    if (!__m68k_state) return;
    __atomic_store_n(&__m68k_state->INTF.SNAP, (uint8_t)1, __ATOMIC_RELEASE);
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("sev" ::: "memory");
}

uint32_t emu68_get_pc(void)
{
    return __m68k_state->PC;
}

int emu68_get_real_ipl(void)
{
    return __m68k_state->INTF.IPL;
}

/* the 68k's own view: the status register (its interrupt mask lives in bits
   8-10) and the pending interrupt flags. A game stuck in a loop waiting for a
   vertical blank that is enabled AND pending is being kept from it by one of
   these. */
/* instructions retired. A 68k just asleep on STOP leaves this standing
   still; one spinning in a loop the JIT never leaves keeps it climbing. The
   two need opposite fixes. */
uint32_t emu68_get_insn_count(void)
{
    return (uint32_t)__m68k_state->INSN_COUNT;
}

/* level 7 - the one a 68k can't mask (dispatch turns INTF.ARM_err into 7).
   The mouse quit uses it when a program has stopped taking ordinary
   interrupts. */
void emu68_raise_nmi(void)
{
    __atomic_store_n(&__m68k_state->INTF.ARM_err, (uint8_t)1, __ATOMIC_RELEASE);
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("sev" ::: "memory");
}

uint32_t emu68_get_vbr(void)
{
    return __atomic_load_n(&__m68k_state->VBR, __ATOMIC_RELAXED);
}

uint32_t emu68_get_sr(void)
{
    return __m68k_state->SR;
}

uint32_t emu68_get_intf(void)
{
    return (uint32_t)__m68k_state->INTF.AGA
         | ((uint32_t)__m68k_state->INTF.IPL << 8)
         | ((uint32_t)__m68k_state->INTF.ARM << 16)
         | ((uint32_t)__m68k_state->INTF.RESET << 24);
}
#endif
