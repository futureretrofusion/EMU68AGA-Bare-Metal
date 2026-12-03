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
extern uint32_t EPOCH;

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
static void frf_68k_warm_reset(struct M68KState *ctx)
{
    M68K_SaveContext(ctx);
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
    /* Kickstart reruns Autoconfig after a warm restart. */
    extern struct ExpansionBoard *__boards_start;
    extern struct ExpansionBoard **board;
    extern int board_idx;
    board=&__boards_start;board_idx=0;
    EPOCH++;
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
    e[loc].arm = unit->mt_ARMEntryPoint;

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

    u.mt_Epoch = EPOCH;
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
            asm volatile ("prfm plil1keep, [%0]"::"r"(un.unit->mt_ARMEntryPoint));

#if EMU68_USE_LRU
            LRU_InsertBlock(un.unit);
#endif
            return un.unit->mt_ARMEntryPoint;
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
int frf_snap_cpu_validate(const void *current,const void *saved,size_t bytes,uint32_t pc)
{
    if(bytes!=offsetof(struct M68KState,INTF))return 0;
    const struct M68KState *c=current;
    struct M68KState v;
    memcpy(&v,saved,bytes);
    if(v.PC!=pc||(v.PC&1)||!(v.SR&SR_S)||!(c->SR&SR_S))return 0;
    /* Restrict to same MMU mapping and supervisor WHDLoad context.
       No changing host mappings or JIT policy through a saved image. */
    if(v.TCR!=c->TCR||v.URP!=c->URP||v.SRP!=c->SRP||
       v.ITT0!=c->ITT0||v.ITT1!=c->ITT1||v.DTT0!=c->DTT0||v.DTT1!=c->DTT1)return 0;
    if(!frf_snap_cpu_address(v.PC,0)||!frf_snap_cpu_address(c->PC,0)||
       !frf_snap_cpu_address(v.A[7].u32,1)||!frf_snap_cpu_address(c->A[7].u32,1))return 0;
    if((v.VBR&3)||!frf_snap_cpu_address(v.VBR,0))return 0;
    return !c->INTF.RESET&&!c->INTF.ARM_err&&!c->INTF.PPC;
}
void frf_snap_jit_reset(void)
{
    /* Same mechanism as the native 68k instruction cache flush. Epoch
       invalidates quick lookups; existing translations must pass CRC. */
    cache_invalidate_all(ICACHE);
    LRU_InvalidateAll();
    ++EPOCH;
    setLastPC(~0u);
    __asm__ volatile("dsb ish; isb" ::: "memory");
}
#endif
void MainLoop()
{
    uint32_t LastPC;
    struct M68KState *ctx = getCTX();

    LRU_InvalidateAll();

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
#ifdef FRF_VIRTUAL_AGA
        if(unlikely(frf_vcia_guest_soft_reset_take())) {
            frf_68k_warm_reset(ctx);
            continue;
        }
#endif

#ifdef FRF_SNAP_DEV_CAPTURE
        unsigned snap_op=frf_snap_take_request();
        if(unlikely(snap_op)){
            /* At a translated-block boundary, not from a custom-register
               abort. Save the live emulated register context first. */
            M68K_SaveContext(ctx);
            (void)frf_snap_capture_dispatch(ctx,offsetof(struct M68KState,INTF),ctx->PC,snap_op);
            M68K_LoadContext(ctx);
            setLastPC(~0u);
            continue;
        }
#endif

#ifndef PISTORM_ANY_MODEL
        if (unlikely(PC == 0)) {
            M68K_SaveContext(ctx);
            return;
        }
#endif

        /* If (unlikely) there was interrupt pending, check if it needs to be processed */
        if (unlikely(ctx->INT64 != 0))
        {
            uint32_t SR, SRcopy;
            int level = 0;
            uint32_t vector;
            uint32_t vbr;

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
                    level = 2;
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
            }

            /* All interrupts masked or new PC loaded and stack swapped, continue with code execution */
        }

        /* Check if JIT cache is enabled */
        uint32_t cacr;
        __asm__ volatile("mov %w0, "REG_CACR_ASM:"=r"(cacr));

        if (likely(cacr & CACR_IE))
        {
            /* The last PC is the same as currently set PC? */
            if (LastPC == PC)
            {
                /* Jump to the code now */
                ARMCode();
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
                    
                    ARMCode();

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
                ARMCode = node->mt_ARMEntryPoint;
                ARMCode();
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
            ARMCode = node->mt_ARMEntryPoint;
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
