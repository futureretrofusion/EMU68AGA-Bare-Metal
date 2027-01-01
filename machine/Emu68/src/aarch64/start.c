/*
    Copyright © 2019 Michal Schulz <michal.schulz@gmx.de>
    https://github.com/michalsc

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include "globals.h"
int debug_cnt;
#include <stdarg.h>
#include <stdint.h>
#include "libdeflate.h"
#include "A64.h"
#include "config.h"
#include "support.h"
#include <emu68/aarch64/mmu.h>
#include "tlsf.h"
#include "devicetree.h"
#include "M68k.h"
#include "HunkLoader.h"
#include "ElfLoader.h"
#include "DuffCopy.h"
#include "EmuLogo.h"
#include "EmuFeatures.h"
#include "RegisterAllocator.h"
#include "md5.h"
#include "disasm.h"
#include "version.h"
#include "cache.h"
#include "sponsoring.h"
#include "spinlock.h"
#include "intc.h"
#include "boards.h"
#ifdef PISTORM_ANY_MODEL
#include "ps_protocol.h"
#endif

void _start();
void _boot();

__asm__("   .section .startup           \n"
"       .globl _start               \n"
"       .globl _boot                \n"
"       .type _start,%function      \n" /* Our kernel image starts with a standard header */
"_boot: b       _start              \n" /* code0: branch to the start */
"       .long   0                   \n" /* code1: not used yet */
"       .quad " xstr(L64(0x00080000)) " \n" /* requested Image offset within the 2MB page */
"       .quad " xstr(L64(KERNEL_RSRVD_PAGES << 21)) "\n" /* Total size of kernel */
#if EMU68_HOST_BIG_ENDIAN
"       .quad " xstr(L64(0xb)) "    \n" /* Flags: Endianess, 4K pages, kernel anywhere in RAM */
#else
"       .quad " xstr(L64(0xa)) "    \n" /* Flags: Endianess, 4K pages, kernel anywhere in RAM */
#endif
"       .quad 0                     \n" /* res2 */
"       .quad 0                     \n" /* res3 */
"       .quad 0                     \n" /* res4 */
"       .long " xstr(L32(0x644d5241)) "\n" /* Magic: ARM\x64 */
"       .long 0                     \n" /* res5 */

".byte 0                            \n"
".align 4                           \n"
"       .globl _verstring_object    \n"
"       .type _verstring_object,%object \n"
"_verstring_object:                 \n"
".string \"" VERSION_STRING "\"     \n"
".byte 0                            \n"
".align 5                           \n"

"_start:                            \n"
"       mrs     x9, MPIDR_EL1       \n" /* Non BSP cores should be sleeping, but put them to sleep if case they were not */
"       ands    x9, x9, #3          \n"
"       b.eq    2f                  \n"
"1:     wfe                         \n"
"       b 1b                        \n"
"2:     mrs     x9, CurrentEL       \n" /* Since we do not use EL2 mode yet, we fall back to EL1 immediately */
"       and     x9, x9, #0xc        \n"
"       cmp     x9, #8              \n"
"       b.eq    leave_EL2           \n" /* In case of EL2 or EL3 switch back to EL1 */
"       b.gt    leave_EL3           \n"
"continue_boot:                     \n"
#if EMU68_HOST_BIG_ENDIAN
"       mrs     x10, SCTLR_EL1      \n" /* If necessary, set endianess of EL1 and EL0 before fetching any data */
"       orr     x10, x10, #(1 << 25) | (1 << 24)\n"
"       msr     SCTLR_EL1, x10      \n"
#endif
/*
    At this point we have correct endianess and the code is executing, but we do not really know where
    we are. The necessary step now is to prepare absolutely basic initial memory map and turn on MMU
*/

"       adrp    x9, __mmu_start     \n" /* First clear the memory for MMU tables, in case there was a trash */
"       add     x9, x9, :lo12:__mmu_start       \n"
"       ldr     w10, =__mmu_size    \n"
"1:     str     xzr, [x9], #8       \n"
"       sub     w10, w10, 8         \n"
"       cbnz    w10, 1b             \n"
"2:                                 \n"

"       adrp    x16, mmu_user_L1    \n" /* x16 - address of user's L1 map */
"       mov     x9, #" xstr(MMU_ISHARE|MMU_ACCESS|MMU_ATTR_UNCACHED|A64_MMU_BLOCK) "\n" /* initial setup: 1:1 uncached for first 4GB */
"       mov     x10, #0x40000000    \n"
"       str     x9, [x16, #0]       \n"
"       add     x9, x9, x10         \n"
"       str     x9, [x16, #8]       \n"
"       add     x9, x9, x10         \n"
"       str     x9, [x16, #16]      \n"
"       add     x9, x9, x10         \n"
"       str     x9, [x16, #24]      \n"

"       adrp    x16, mmu_kernel_L1  \n" /* x16 - address of kernel's L1 map */
"       adrp    x17, mmu_kernel_L2  \n" /* x17 - address of kernel's L2 map */

"       orr     x9, x17, #3         \n" /* valid + page table */
"       str     x9, [x16]           \n" /* Entry 0 of the L1 kernel map points to L2 map now */

"       mov     x9, #" xstr(MMU_ISHARE|MMU_ACCESS|MMU_ATTR_CACHED|A64_MMU_BLOCK) "\n" /* Prepare 1:1 cached map of the address space from 0x0 at 0xffffff9000000000 (first 320GB) */
"       mov     x18, 320            \n"
"       add     x19, x16, #64*8     \n"
"1:     str     x9, [x19], #8       \n"
"       add     x9, x9, x10         \n"
"       sub     x18, x18, #1        \n"
"       cbnz    x18, 1b             \n"

"       adrp    x16, _boot          \n" /* x16 - address of our kernel + offset */
"       and     x16, x16, #~((1 << 21) - 1) \n" /* get the 2MB page */
"       movk    x16, #" xstr(MMU_ISHARE|MMU_ACCESS|MMU_ATTR_CACHED|A64_MMU_BLOCK) "\n" /* set page attributes */
"       mov     x9, #" xstr(KERNEL_SYS_PAGES) "\n" /* Enable all pages used by the kernel */
"1:     str     x16, [x17], #8      \n" /* Store pages in the L2 map */
"       add     x16, x16, #0x200000 \n" /* Advance phys address by 2MB */
"       sub     x9, x9, #1          \n"
"       cbnz    x9, 1b              \n"

/*
    MMU Map is prepared. We can continue
*/

"       ldr     x9, =_boot          \n" /* Set up stack */
"       mov     sp, x9              \n"
"       mov     x10, #0x00300000    \n" /* Enable signle and double VFP coprocessors in EL1 and EL0 */
"       msr     CPACR_EL1, x10      \n"
"       isb     sy                  \n"
"       isb     sy                  \n" /* Drain the insn queue */
"       ic      IALLU               \n" /* Invalidate entire instruction cache */
"       isb     sy                  \n"

                                        /* Attr0 - write-back cacheable RAM, Attr1 - device, Attr2 - non-cacheable, Attr3 - write-through */
"       ldr     x10, =" xstr(A64_MMU_MAIR_EL1) "\n"
"       msr     MAIR_EL1, x10       \n" /* Set memory attributes */

"       ldr     x10, =0x1b5193519   \n" /* Upper and lower enabled, both 39bit in size, 36bit IPS */
"       msr     TCR_EL1, x10        \n"

"       adrp    x10, mmu_user_L1    \n" /* Load table pointers for low and high memory regions */
"       msr     TTBR0_EL1, x10      \n" /* Initially only 4GB in each region is mapped, the rest comes later */
"       adrp    x10, mmu_kernel_L1  \n"
"       msr     TTBR1_EL1, x10      \n"

"       isb     sy                  \n"
"       mrs     x10, SCTLR_EL1      \n"
"       orr     x10, x10, #1        \n"
"       msr     SCTLR_EL1, x10      \n"
"       isb     sy                  \n"

"       ldr     x9, =__bss_start    \n"
"       ldr     w10, =__bss_size    \n"
"       cbz     w10, 2f             \n"
"1:     str     xzr, [x9], #8       \n"
"       sub     w10, w10, 8         \n"
"       cbnz    w10, 1b             \n"
"2:     ldr     x30, =boot          \n"
"       br      x30                 \n"

"leave_EL3:                         \n"
#if EMU68_HOST_BIG_ENDIAN
"       mrs     x10, SCTLR_EL3      \n" /* If necessary, set endianess of EL3 before fetching any data */
"       orr     x10, x10, #(1 << 25)\n"
"       msr     SCTLR_EL3, x10      \n"
#endif
"       adr     x10, leave_EL2      \n" /* Fallback to continue_boot in EL2 here below */
"       msr     ELR_EL3, x10        \n"
"       ldr     w10, =0x000003c9    \n"
"       msr     SPSR_EL3, x10       \n"
"       eret                        \n"

"leave_EL2:                         \n"
#if EMU68_HOST_BIG_ENDIAN
"       mrs     x10, SCTLR_EL2      \n" /* If necessary, set endianess of EL2 before fetching any data */
"       orr     x10, x10, #(1 << 25)\n"
"       msr     SCTLR_EL2, x10      \n"
#endif
"       mrs     x10, MDCR_EL2       \n" /* Enable event counters */
"       orr     x10, x10, #0x80     \n"
"       msr     MDCR_EL2, x10       \n"
"       mov     x10, #3             \n" /* Enable CNTL access from EL1 and EL0 */
"       msr     CNTHCTL_EL2, x10    \n"
"       mov     x10, #0x80000000    \n" /* EL1 is AArch64 */
"       msr     HCR_EL2, x10        \n"
"       adr     x10, continue_boot  \n" /* Fallback to continue_boot in EL1 */
"       msr     ELR_EL2, x10        \n"
"       ldr     w10, =0x000003c5    \n"
"       msr     SPSR_EL2, x10       \n"
"       eret                        \n"

"       .section .text              \n"
);

void move_kernel(intptr_t from, intptr_t to);
__asm__(
"       .globl move_kernel          \n"
"       .type move_kernel,%function \n" /* void move_kernel(intptr_t from, intptr_t to) */
"move_kernel:                       \n" /* x0: from, x1: to */
"       stp     x28, x29, [sp, #-16]! \n"
"       adrp    x2, _boot           \n" /* Clean stack */
"       mov     w3, w2              \n"
"1:     sub     x2, x2, #32         \n"
"       dc      civac, x2           \n"
"       sub     w3, w3, #32         \n"
"       cbnz    w3, 1b              \n"
"       dsb     sy                  \n"
"       movz    x28, #0xffff, lsl #48\n" /* 0xffffff9000000000 - this is where the phys starts from */
"       movk    x28, #0xff90, lsl #32\n"
"       add     x0, x0, x28         \n" /* x0: phys "from" in topmost part of addr space */
"       add     x1, x1, x28         \n" /* x1: phys "to" in topmost part of addr space */
"       mov     x2, #" xstr(KERNEL_SYS_PAGES << 21) "\n"
"       mov     x3, x0              \n"
"       mov     x4, x1              \n"
"       sub     x7, x1, x0          \n" /* x7: delta = (to - from) */
"2:     ldp     x5, x6, [x3], #16   \n" /* Copy kernel to new location */
"       stp     x5, x6, [x4], #16   \n"
"       ldp     x5, x6, [x3], #16   \n"
"       stp     x5, x6, [x4], #16   \n"
"       ldp     x5, x6, [x3], #16   \n"
"       stp     x5, x6, [x4], #16   \n"
"       ldp     x5, x6, [x3], #16   \n"
"       stp     x5, x6, [x4], #16   \n"
"       sub     x2, x2, #64         \n"
"       cbnz    x2, 2b              \n"

"       mrs     x5, TTBR1_EL1       \n"
"       add     x5, x5, x7          \n"
"       msr     TTBR1_EL1, x5       \n" /* Load new TTBR1 */
"       mrs     x5, TTBR0_EL1       \n"
"       add     x5, x5, x7          \n"
"       msr     TTBR0_EL1, x5       \n" /* Load new TTBR0 */

"       dsb     ish                 \n"
"       tlbi    VMALLE1IS           \n" /* Flush tlb */
"       dsb     sy                  \n"
"       isb                         \n"

/* Fix kernel MMU table */

"       adrp    x5, _boot           \n"
"       adr     x2, 1f              \n"
"       and     x2, x2, 0x7fffffffff\n"
"       add     x2, x2, x1          \n"
"       br      x2                  \n"
"1:     mrs     x2, TTBR1_EL1       \n" /* Take address of L1 MMU map */
"       and     x2, x2, 0x7ffffff000\n" /* Discard the top 25 bits and lowest 12 bits */
"       add     x2, x2, x28         \n" /* Go to the 1:1 map at top of ram */
"       ldr     x3, [x2]            \n" /* Get first entry - pointer to L2 table */
"       add     x3, x3, x7          \n" /* Add delta */
"       str     x3, [x2]            \n" /* Store back */
"       dsb     ish                 \n"
"       tlbi    VMALLE1IS           \n" /* Flush tlb */
"       dsb     sy                  \n"
"       isb                         \n"
"       and     x2, x3, 0x7ffffff000\n" /* Copy L2 pointer to x5, discard the top 25 bits and bottom 12 bits*/
"       and     x5, x5, 0xffffff8000000000 \n"
"       add     x2, x2, x28         \n"
"       mov     x4, #" xstr(KERNEL_SYS_PAGES) "\n"
"1:     ldr     x3, [x2]            \n" /* Get first entry - pointer to page */
"       add     x3, x3, x7          \n" /* Add delta */
"       str     x3, [x2], #8        \n" /* Store back */
"       dsb     ish                 \n"
"       tlbi    vae1, x5            \n"
"       dsb     ish                 \n"
"       isb                         \n"
"       add     x5, x5, #0x200000   \n"
"       sub     x4, x4, #1          \n" /* Repeat for all kernel pages */
"       cbnz    x4, 1b              \n"
"       ldp     x28, x29, [sp], #16 \n"
"       ret                         \n" /* Return! */
);

#if EMU68_HOST_BIG_ENDIAN
static __attribute__((used)) const char bootstrapName[] = "Emu68 runtime/AArch64 BigEndian";
#else
static __attribute__((used)) const char bootstrapName[] = "Emu68 runtime/AArch64 LittleEndian";
#endif

extern uintptr_t local_intc_base;
extern int __bootstrap_end;
extern const struct BuildID g_note_build_id;

void print_build_id()
{
    const uint8_t *build_id_data = &g_note_build_id.bid_Data[g_note_build_id.bid_NameLen];

    kprintf("[BOOT] Build ID: ");
    for (unsigned i = 0; i < g_note_build_id.bid_DescLen; ++i) {
        kprintf("%02x", build_id_data[i]);
    }
    kprintf("\n");
}


void M68K_StartEmu(void *addr, void *fdt);
void __vectors_start(void);
extern int debug_cnt;
int enable_cache = 0;
int limit_2g = 0;
int chip_slowdown;
int dbf_slowdown;
int emu68_icnt = EMU68_M68K_INSN_DEPTH;
int emu68_ccrd = EMU68_CCR_SCAN_DEPTH;
int emu68_irng = EMU68_BRANCH_INLINE_DISTANCE;

#ifdef PISTORM_ANY_MODEL
#include "ps_protocol.h"
static int blitwait;
static int membench = 0;
#endif

extern const char _verstring_object[];
uint32_t _vernumber_object[3] = { VERSION_MAJOR, VERSION_MINOR, VERSION_PATCH };

void _secondary_start();
__asm__(
"       .balign  32                 \n"
"       .globl  _secondary_start    \n"
"_secondary_start:                  \n"
"       mrs     x9, CurrentEL       \n" /* Since we do not use EL2 mode yet, we fall back to EL1 immediately */
"       and     x9, x9, #0xc        \n"
"       cmp     x9, #8              \n"
"       b.eq    _sec_leave_EL2      \n" /* In case of EL2 or EL3 switch back to EL1 */
"       b.gt    _sec_leave_EL3      \n"
"_sec_continue_boot:                \n"

"       adrp    x9, temp_stack      \n" /* Set up stack */
"       add     x9, x9, #:lo12:temp_stack\n"
"       ldr     x9, [x9]            \n"
"       mov     sp, x9              \n"

"2:     ldr     x30, =secondary_boot\n"
"       br      x30                 \n"

"_sec_leave_EL3:                    \n"
#if EMU68_HOST_BIG_ENDIAN
"       mrs     x10, SCTLR_EL3      \n" /* If necessary, set endianess of EL3 before fetching any data */
"       orr     x10, x10, #(1 << 25)\n"
"       msr     SCTLR_EL3, x10      \n"
#endif
"       adr     x10, _sec_leave_EL2 \n" /* Fallback to continue_boot in EL2 here below */
"       msr     ELR_EL3, x10        \n"
"       ldr     w10, =0x000003c9    \n"
"       msr     SPSR_EL3, x10       \n"
"       eret                        \n"

"_sec_leave_EL2:                    \n"
#if EMU68_HOST_BIG_ENDIAN
"       mrs     x10, SCTLR_EL2      \n" /* If necessary, set endianess of EL2 before fetching any data */
"       orr     x10, x10, #(1 << 25)\n"
"       msr     SCTLR_EL2, x10      \n"
"       mrs     x10, SCTLR_EL1      \n" /* If necessary, set endianess of EL1 and EL0 before fetching any data */
"       orr     x10, x10, #(1 << 25) | (1 << 24)\n"
"       msr     SCTLR_EL1, x10      \n"
#endif
"       mrs     x10, MDCR_EL2       \n" /* Enable event counters */
"       orr     x10, x10, #0x80     \n"
"       msr     MDCR_EL2, x10       \n"
"       mov     x10, #3             \n" /* Enable CNTL access from EL1 and EL0 */
"       msr     CNTHCTL_EL2, x10    \n"
"       mov     x10, #0x80000000    \n" /* EL1 is AArch64 */
"       msr     HCR_EL2, x10        \n"
"       ldr     x10, =_sec_continue_boot  \n" /* Fallback to continue_boot in EL1 */
"       msr     ELR_EL2, x10        \n"
"       ldr     w10, =0x000003c5    \n"
"       msr     SPSR_EL2, x10       \n"

"       mov     x10, #0x00300000    \n" /* Enable signle and double VFP coprocessors in EL1 and EL0 */
"       msr     CPACR_EL1, x10      \n"
                                        /* Attr0 - write-back cacheable RAM, Attr1 - device, Attr2 - non-cacheable */
"       ldr     x10, =" xstr(A64_MMU_MAIR_EL1) "\n"
"       msr     MAIR_EL1, x10       \n" /* Set memory attributes */

"       ldr     x10, =0x1b5193519    \n" /* Upper and lower enabled, both 39bit in size, 36bit IPS */
"       msr     TCR_EL1, x10        \n"

"       adrp    x10, mmu_user_L1    \n" /* Load table pointers for low and high memory regions */
"       msr     TTBR0_EL1, x10      \n"
"       adrp    x10, mmu_kernel_L1  \n"
"       msr     TTBR1_EL1, x10      \n"

"       mrs     x10, SCTLR_EL1      \n"
"       orr     x10, x10, #1        \n"
"       msr     SCTLR_EL1, x10      \n"

"       eret                        \n"
"       .ltorg                      \n"
);

volatile uint64_t temp_stack;
volatile uint8_t boot_lock;
uintptr_t aga_chip_base = 0;     /* AGA-STORM */
uint32_t aga_chip_size = 0;
int aga_mode = 0;
#ifdef AGA_PISTORM
#include "aga_glue.h"
#include "frf_machine_set.h"
#endif

void serial_writer();

/* The core of the PowerPC JIT. Standalone, core 3 is the chipset: core 2, whose HDMI sound upkeep
   then runs on core 1 (frf_core1_service, arm/aga_hdmi.c). */
#ifdef FRF_VIRTUAL_AGA
#define PPC_CORE 2
/* "key=value" on the command line, the whole of it: find_token() stops at the "=" and takes any value */
static int frf_token_is(const char *s, const char *want)
{
    while (s && (s = find_token(s, want))) {
        int i = 0;
        while (want[i] && s[i] == want[i]) i++;
        if (!want[i] && (s[i] == 0 || s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) return 1;
        while (*s && *s != ' ' && *s != '\t') s++;
    }
    return 0;
}
/* The PowerPC has its core and its memory from power-on; globals.ppc_enable is whether AmigaOS has it now.
   The menu switches it (frf_ppc_next) with the next Amiga reset. */
static volatile int frf_ppc_core;
#else
#define PPC_CORE 3
#define frf_ppc_core (globals.ppc_enable)
#endif

void secondary_boot(void)
{
    uint64_t cpu_id;
    uint64_t tmp;
    of_node_t *e = NULL;
    int async_log = 0;

    __asm__ volatile("mrs %0, MPIDR_EL1":"=r"(cpu_id));
   
    cpu_id &= 3;
    
    /* Enable caches and cache maintenance instructions from EL0 */
    __asm__ volatile("mrs %0, SCTLR_EL1":"=r"(tmp));
    tmp |= (1 << 2) | (1 << 12);    // Enable D and I caches
    tmp |= (1 << 26);               // Enable Cache clear instructions from EL0
    tmp &= ~0x18;                   // Disable stack alignment check
    __asm__ volatile("msr SCTLR_EL1, %0"::"r"(tmp));

    __asm__ volatile("msr VBAR_EL1, %0"::"r"((uintptr_t)&__vectors_start));

    __asm__ volatile("mrs %0, CNTFRQ_EL0":"=r"(tmp));

    __asm__ volatile("mrs %0, PMCR_EL0":"=r"(tmp));
    tmp |= 5; // Enable event counting and reset cycle counter
    __asm__ volatile("msr PMCR_EL0, %0; isb"::"r"(tmp));
    tmp = 0x80000000; // Enable cycle counter
    __asm__ volatile("msr PMCNTENSET_EL0, %0; isb"::"r"(tmp));

    kprintf("[BOOT] Started CPU%d\n", cpu_id);
    
    if (cpu_id == 1)
    {
        e = dt_find_node("/chosen");
        if (e)
        {
            of_property_t * prop = dt_find_property(e, "bootargs");
            if (prop)
            {
                if (strstr(prop->op_value, "async_log"))
                    async_log = 1;
            }
        }
    }

    if (cpu_id == PPC_CORE && frf_ppc_core) {
        extern void InitPPC();
        InitPPC();
    }

    __atomic_clear(&boot_lock, __ATOMIC_RELEASE);

#if defined(FRF_PI4_XHCI_HID) && defined(FRF_VIRTUAL_AGA)
    if (cpu_id == 1) {
        extern void frf_pi4_xhci_hid_main(void);
        frf_pi4_xhci_hid_main();                /* the Pi 4's USB (src/frf_xhci) */
    }
#elif defined(FRF_USB_HOST) && defined(FRF_VIRTUAL_AGA)
#ifdef FRF_USB_NATIVE_DWC2
    /* Native USB core must not miss its one-time startup because AGA memory
       was published after CPU1 passed this point. The worker itself waits
       for the CPU0 USB boot gate before touching registers or mailbox. */
    if (cpu_id == 1) {
        extern void frf_post_native_usb_cpu1_seen(unsigned chip_base_set);
        extern void frf_usb_main(void);
        frf_post_native_usb_cpu1_seen(aga_chip_base != 0u);
        frf_usb_main();
    }
#else
    if (cpu_id == 1 && aga_chip_base) {
        extern void frf_usb_main(void);
        frf_usb_main();
    }
#endif
#endif

#ifdef AGA_PISTORM
    if (cpu_id == 3 && aga_chip_base) {
        aga_chipset_main();     /* nikad se ne vraća; parkiran dok se ne uključi */
    }
    /* core 1 idles unless async_log wants it: HAM6 on the RGB port (aga_rgbout.c) */
#ifndef FRF_VIRTUAL_AGA
    if (cpu_id == 1 && aga_chip_base && !async_log) {
        aga_rgbout_main();      /* nikad se ne vraća; parkiran dok ga igra ne uključi */
    }
#endif
#endif

    if (cpu_id == PPC_CORE && frf_ppc_core) {
        extern void StartupPPC();
        StartupPPC();
    }

#ifdef PISTORM_ANY_MODEL
#ifndef FRF_VIRTUAL_AGA
    if (cpu_id == 1)
    {
        if (async_log)
            serial_writer();
    }
    else if (cpu_id == 2)
    {
        ps_housekeeper();
    }
#else
    (void)async_log;
    if (cpu_id == 1 && aga_chip_base && frf_ppc_core) {       /* no USB: the sound still needs its upkeep */
        extern void frf_core1_service(void);
        for (;;) { frf_core1_service(); __asm__ volatile("yield"); }
    }
    if (cpu_id == 2 && aga_chip_base) {
        /* FRF v0.10.15 STANDALONE FIREWALL:
           CPU2 services only Raspberry-Pi-side presentation.  Do NOT call
           aga_audio_bus_service(): that legacy wrapper also owns the donor
           Amiga's real-Paula crystal probe / DMA-ring backend. */
        extern void aga_hvs_service(void);
        extern void aga_hdmi_service(void);
        kprintf("[BOOT] FRF v0.10.15: CPU2 standalone HVS/HDMI only; physical Amiga bus firewalled\n");
        for (;;) {
            aga_hvs_service();
            aga_hdmi_service();
            __asm__ volatile("yield");
        }
    }
#endif
#else
    (void)async_log;
#endif

    while(1) { __asm__ volatile("wfe"); }
}
uintptr_t vid_base;

uintptr_t unicam_base;
uintptr_t unicam_size = 2 * 1024 * 1024;

/* Amiga checksum, taken from AROS source code */
int amiga_checksum(uint8_t *mem, uintptr_t size, uintptr_t chkoff, int update)
{
    uint32_t oldcksum = 0, cksum = 0, prevck = 0;
    uintptr_t i;

    for (i = 0; i < size; i+=4) {
        uint32_t val = (mem[i+0] << 24) +
                       (mem[i+1] << 16) +
                       (mem[i+2] <<  8) +
                       (mem[i+3] <<  0);

        /* Clear existing checksum */
        if (update && (i == chkoff)) {
                oldcksum = val;
                val = 0;
        }

        cksum += val;
        if (cksum < prevck)
            cksum++;
        prevck = cksum;
    }

    cksum = ~cksum;

    if (update && cksum != oldcksum) {
        kprintf("Updating checksum from 0x%08x to 0x%08x\n", oldcksum, cksum);
        
        mem[chkoff + 0] = (cksum >> 24) & 0xff;
        mem[chkoff + 1] = (cksum >> 16) & 0xff;
        mem[chkoff + 2] = (cksum >>  8) & 0xff;
        mem[chkoff + 3] = (cksum >>  0) & 0xff;

        return 1;
   }

   return 0;
}

static void *my_malloc(size_t s)
{
    return tlsf_malloc(tlsf, s);
}

static void my_free(void *ptr)
{
    return tlsf_free(tlsf, ptr);
}

void *firmware_file = NULL;
uint32_t firmware_size = 0;
uint32_t cs_dist = 1;
uint32_t vid_memory = 16;

#ifdef PISTORM_ANY_MODEL
int rom_copy = 0;
uint32_t bus_window_start = 0;  /* AGA-STORM: bus_window= */
uint32_t bus_window_size = 0;
extern void mmu_unmap(uintptr_t virt, uintptr_t length);
int recalc_checksum = 0;
int buptest = 0;
int bupiter = 5;
int fast_page0 = 0;
#endif

uint8_t slot_set = 0;

void force_pistorm_model(uint8_t model);

void parse_cmdline(const char *cmdline)
{
    const char *tok;

    globals.debug_not_implemented = !!find_token(cmdline, "debug_not_implemented");
#ifdef FRF_VIRTUAL_AGA
    { extern volatile int frf_usb_next; if (find_token(cmdline, "usb.neptune")) frf_usb_next = 1; }
#endif
    globals.ppc_enable = !!find_token(cmdline, "ppc_enable");
    enable_cache = !!find_token(cmdline, "enable_cache");
    limit_2g = !!find_token(cmdline, "limit_2g");

#ifdef PISTORM_ANY_MODEL
    int force_ps16 = !!find_token(cmdline, "ps16");
    int force_ps32 = !!find_token(cmdline, "ps32");

    if (force_ps16) force_pistorm_model(PISTORM_MODEL_16);
    else if (force_ps32) force_pistorm_model(PISTORM_MODEL_32);
#endif


    globals.fpu_disable = !!find_token(cmdline, "nofpu");
    globals.debug = !!find_token(cmdline, "debug");
    globals.disasm = !!find_token(cmdline, "disassemble");

    if ((tok = find_token(cmdline, "ICNT=")))
    {
        uint32_t val = 0;
        const char *c = &tok[5];

        for (int i = 0; i < 4; i++)
        {
            if (c[i] < '0' || c[i] > '9')
                break;

            val = val * 10 + c[i] - '0';
        }

        if (val == 0)
            val = 1;
        if (val > 256)
            val = 256;

        emu68_icnt = val;
    }
    if ((tok = find_token(cmdline, "CCRD=")))
    {
        uint32_t val = 0;
        const char *c = &tok[5];

        for (int i = 0; i < 4; i++)
        {
            if (c[i] < '0' || c[i] > '9')
                break;

            val = val * 10 + c[i] - '0';
        }

        if (val > 31)
            val = 31;

        emu68_ccrd = val;
    }
    if ((tok = find_token(cmdline, "IRNG=")))
    {
        uint32_t val = 0;
        const char *c = &tok[5];

        for (int i = 0; i < 7; i++)
        {
            if (c[i] < '0' || c[i] > '9')
                break;

            val = val * 10 + c[i] - '0';
        }

        if (val > 65535)
            val = 65535;

        emu68_irng = val;
    }

    if ((tok = find_token(cmdline, "cs_dist=")) || (tok = find_token(cmdline, "SCS=")))
    {
        uint32_t cs = 0;

        for (int i = 0; i < 4; i++)
        {
            if (tok[8 + i] < '0' || tok[8 + i] > '9')
                break;

            cs = cs * 10 + tok[8 + i] - '0';
        }

        if (cs == 0)
            cs = 1;

        if (cs > 8)
        {
            cs = 8;
        }

        cs_dist = cs;
    }

#ifdef PISTORM_ANY_MODEL

#if !defined(PISTORM_CLASSIC)
    if (find_token(cmdline, "two_slot"))
    {
        extern uint32_t use_2slot;
        use_2slot = 1;
        slot_set = 1;
    }
    else if (find_token(cmdline, "one_slot"))
    {
        extern uint32_t use_2slot;
        use_2slot = 0;
        slot_set = 1;
    }
#endif

    fast_page0 = !!find_token(cmdline, "fast_page_zero");

    globals.zorro_disable = !!find_token(cmdline, "z3_disable");

    /* CPU mode at power-on, the menu changes it: aga.interpreter=1 (when the
       68k's cache is off, or tracing) or 2 (always); aga.cpuips=1400000 */
    {
        extern volatile uint8_t frf_cpu_interpreter;
        extern volatile uint32_t frf_cpu_speed_ips;
        const char *o = find_token(cmdline, "aga.interpreter=");
        if (o && o[16] >= '0' && o[16] <= '2') frf_cpu_interpreter = (uint8_t)(o[16] - '0');
        if ((o = find_token(cmdline, "aga.cpuips="))) {
            uint32_t v = 0;
            for (o += 11; *o >= '0' && *o <= '9'; o++) v = v * 10u + (uint32_t)(*o - '0');
            if (v >= 100000u) frf_cpu_speed_ips = v;
        }
    }
    /* The Amiga to start with, the menu changes it: frf.chipset=ecs|ocs,
       frf.video=ntsc|ntsc50, frf.chip=512|1024 */
    {
        const char *o = find_token(cmdline, "frf.chipset=");
        if (o) frf_machine_next.chipset = o[12] == 'e' ? 1 : o[12] == 'o' ? 2 : 0;
        if ((o = find_token(cmdline, "frf.video=")) && o[10] == 'n') frf_machine_next.video = o[14] == '5' ? 2 : 1;
        { extern volatile int frf_pacing_allowed; if (find_token(cmdline, "no_bus_pacing")) frf_pacing_allowed = 0; }
        if ((o = find_token(cmdline, "frf.chip="))) frf_machine_next.chip = o[9] == '5' ? 0 : o[9] == '1' ? 1 : 2;
    }

    chip_slowdown = find_token(cmdline, "chip_slowdown") || find_token(cmdline, "SC");

    dbf_slowdown = find_token(cmdline, "dbf_slowdown") || find_token(cmdline, "DBF");

    blitwait = find_token(cmdline, "blitwait") || find_token(cmdline, "BW");

    if ((tok = find_token(cmdline, "membench=")))
    {
        uint32_t bench = 0;
        for (int i = 0; i < 4; i++)
        {
            if (tok[9 + i] < '0' || tok[9 + i] > '9')
                break;

            bench = bench * 10 + tok[9 + i] - '0';
        }

        if (bench > 2047)
        {
            bench = 2047;
        }

        membench = bench;
    }
    if ((tok = find_token(cmdline, "buptest=")))
    {
        uint32_t bup = 0;

        for (int i = 0; i < 4; i++)
        {
            if (tok[8 + i] < '0' || tok[8 + i] > '9')
                break;

            bup = bup * 10 + tok[8 + i] - '0';
        }

        if (bup > 2048)
        {
            bup = 2048;
        }

        buptest = bup;
    }
    if ((tok = find_token(cmdline, "bupiter=")))
    {
        uint32_t iter = 0;

        for (int i = 0; i < 2; i++)
        {
            if (tok[8 + i] < '0' || tok[8 + i] > '9')
                break;

            iter = iter * 10 + tok[8 + i] - '0';
        }

        if (iter > 9)
        {
            iter = 9;
        }

        bupiter = iter;
    }
    if ((tok = find_token(cmdline, "vc4.mem=")))
    {
        uint32_t vmem = 0;

        for (int i = 0; i < 3; i++)
        {
            if (tok[8 + i] < '0' || tok[8 + i] > '9')
                break;

            vmem = vmem * 10 + tok[8 + i] - '0';
        }

        if (vmem <= 256)
        {
            vid_memory = vmem & ~1;
        }
    }
#ifdef AGA_PISTORM
    /* virtualni chip RAM rezerviran je u oba moda: ECS bootovi drže chipset
       parkiranim i prebacuju se na njega u vrijeme izvođenja za WHDLoad igre (sandbox mod) */
    aga_chip_size = 2 << 20;
    if (find_token(cmdline, "aga.nosandbox"))
        aga_chip_size = 0;
    /* aga.nohdmiaudio: ostavi HDMI audio na miru; aga.hdmiforce: koristi ga čak
       kad firmware ne prijavljuje HDMI clock (aga_hdmi.c) */
    if (find_token(cmdline, "aga.nohdmiaudio"))
        aga_hdmi_audio_off = 1;
    if (find_token(cmdline, "aga.hdmiforce"))
        aga_hdmi_force = 1;
    {
        /* aga.enter_stop=N: stop sandbox entry after step N. Bring-up aid -
           a failed entry needs a power cut, which resets the Pi and wipes the
           damn diag log, so "is the machine still alive" is the only
           observable. */
        const char *ls = find_token(cmdline, "aga.loop_stop=");
        if (ls) {
            ls += sizeof("aga.loop_stop=") - 1;
            aga_loop_stop = 0;
            while (*ls >= (char)0x30 && *ls <= (char)0x39)
                aga_loop_stop = aga_loop_stop * 10 + (*ls++ - 0x30);
        }
        /* aga.cia=N: what a sandboxed game is told about the real CIAs.
             0  nothing - the old behaviour
             1  PORTS (level 2, keyboard and mouse) mirrored when it sleeps
             2  PORTS and EXTER (level 6, the CIA-B timers)
           2 is what a game waiting on a CIA-B timer needs, and what a game
           with its own level 6 handler can choke on - hence the damn switch
           without a rebuild. */
        const char *cw = find_token(cmdline, "aga.cia=");
        if (cw) {
            cw += sizeof("aga.cia=") - 1;
            aga_cia_mirror = 0;
            while (*cw >= (char)0x30 && *cw <= (char)0x39)
                aga_cia_mirror = aga_cia_mirror * 10 + (*cw++ - 0x30);
        }
        /* aga.keepciab: ostavi izvore CIA-B prekida na miru kad WHDLoad
           preuzme stroj. Zadano su utišani jer se igra
           bez level 6 handlera utapa u razini 6 koju je OS ostavio u radu
           (Banshee), ali igra koja GA IMA može ostati čekati timer
           koji više ne otkucava. */
        if (find_token(cmdline, "aga.keepciab")) {
            aga_keep_ciab = 1;
        }
        /* aga.mmu: remapiraj 68k adresu 0 ARM MMU-om (prvotni dizajn).
           Zadano je sada abort-handlerov redirect, koji ostavlja Emu68ove page
           tablice na miru. Zadržano da se to dvoje može usporediti na istoj igri. */
        if (find_token(cmdline, "aga.mmu")) {
            aga_use_mmu = 1;
            kprintf("[BOOT] AGA-STORM: sandbox uses the MMU remap\n");
        }
        /* A Pi 3 gets the MMU remap by default. Measured 2026-09-14: its A53
           cluster burned 10.7 ms of a 20 ms frame in the abort handler for
           96k chip RAM accesses, starving the game and the chipset core both;
           mapped, they're plain stores. The Pi 4 keeps the redirect it has
           shipped with. aga.nommu forces the redirect on a Pi 3 for A/B. */
        /* only the Pi 3 kernel maps chip RAM on a Pi 3; the Pi 4 kernel keeps
           the redirect wherever it runs */
#ifdef AGA_PI3
        const int aga_pi3_kernel = 1;
#else
        const int aga_pi3_kernel = 0;
#endif
        if (find_token(cmdline, "aga.nommu")) {
            aga_use_mmu = 0;
            kprintf("[BOOT] AGA-STORM: aga.nommu - sandbox uses the abort-handler redirect\n");
        } else {
            uint64_t f;
            __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
            if (aga_pi3_kernel && f <= 20000000 && !aga_use_mmu) {
                aga_use_mmu = 1;
                kprintf("[BOOT] AGA-STORM: Pi 3 - sandbox uses the MMU remap\n");
            }
        }
        const char *lv = find_token(cmdline, "aga.leave_stop=");
        if (lv) {
            lv += sizeof("aga.leave_stop=") - 1;
            aga_leave_stop = 0;
            while (*lv >= (char)0x30 && *lv <= (char)0x39)
                aga_leave_stop = aga_leave_stop * 10 + (*lv++ - 0x30);
            kprintf("[BOOT] AGA-STORM: sandbox leave stops after step %d\n",
                    aga_leave_stop);
        }
        const char *st = find_token(cmdline, "aga.enter_stop=");
        if (st) {
            st += sizeof("aga.enter_stop=") - 1;
            aga_enter_stop = 0;
            while (*st >= (char)0x30 && *st <= (char)0x39)
                aga_enter_stop = aga_enter_stop * 10 + (*st++ - 0x30);
            kprintf("[BOOT] AGA-STORM: sandbox entry stops after step %d\n",
                    aga_enter_stop);
        }
    }
    if ((tok = find_token(cmdline, "aga")))
    {
        aga_mode = 1;
        aga_chip_size = 2 << 20;
        if (frf_token_is(cmdline, "aga.chip=1"))
            aga_chip_size = 1 << 20;
        kprintf("[BOOT] AGA-STORM virtual chipset enabled, %d KB chip RAM\n", aga_chip_size >> 10);
        /* nativnu sliku renderira Pi: drži Framethrower (unicam) u mirovanju */
        {
            of_node_t *un = dt_find_node("/emu68/unicam");
            if (un) {
                of_property_t *st = dt_find_property(un, "status");
                if (st) {
                    st->op_value = (void *)"disabled";
                    st->op_length = 9;
                    kprintf("[BOOT] AGA-STORM: unicam/Framethrower disabled in AGA mode\n");
                }
            }
        }
    }
#endif
#ifdef FRF_VIRTUAL_AGA
    aga_mode = 1;
    aga_chip_size = 2u << 20;
    aga_use_mmu = 1;
    /* v0.9.1: keep Emu68 virtual Zorro autoconfig active so the
       Emu68 ROM board (devicetree.resource + brcm-sdhc.device) is visible
       to the standalone Amiga. Physical PiStorm bus startup remains
       independently disabled by FRF_VIRTUAL_AGA. */
    globals.zorro_disable = 0;
#ifdef FRF_PPC_TRIAL
    {
        extern volatile int frf_ppc_next;
        frf_ppc_core = 1;
        frf_ppc_next = !frf_token_is(cmdline, "ppc=off");
        { extern void frf_settings_early(int off); frf_settings_early(frf_token_is(cmdline, "frf.settings=off")); }
        globals.ppc_enable = frf_ppc_next;
    }
#else
    globals.ppc_enable = 0;
#endif
    fast_page0 = 0;
    kprintf("[BOOT] FRF virtual AGA v0.10.15 COHERENT-MMU: machine mode, 2048 KB chip, MMU, no physical bus\n");
#endif
    if ((tok = find_token(cmdline, "checksum_rom")))
    {
        recalc_checksum = 1;
    }
    if ((tok = find_token(cmdline, "copy_rom=")))
    {
        tok += 9;
        int c = 0;

        for (int i = 0; i < 4; i++)
        {
            if (tok[i] < '0' || tok[i] > '9')
                break;

            c = c * 10 + tok[i] - '0';
        }

        switch (c)
        {
            case 256:
                rom_copy = 256;
                break;
            case 512:
                rom_copy = 512;
                break;
            case 1024:
                rom_copy = 1024;
                break;
            case 2048:
                rom_copy = 2048;
                break;
            default:
                break;
        }
    }
    /* AGA-STORM: bus_window=<start>,<size> (hex, 0x neobavezno) ostavlja taj
       dio ROM kopije $F00000-$F7FFFF nemapiranim, pa 68k doseže
       Amiga sabirnicu tamo - side-port IDE adapter na $F20000 uz ROM od 1 MB */
    if ((tok = find_token(cmdline, "bus_window=")))
    {
        uint32_t v[2] = { 0, 0 };
        tok += 11;

        for (int n = 0; n < 2; n++)
        {
            if (tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X'))
                tok += 2;

            for (int i = 0; i < 8; i++, tok++)
            {
                char ch = *tok;
                int d = (ch >= '0' && ch <= '9') ? ch - '0' :
                        (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10 :
                        (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10 : -1;
                if (d < 0)
                    break;

                v[n] = (v[n] << 4) | d;
            }

            if (n == 0 && *tok++ != ',')
                break;
        }

        if (v[1] != 0 && (v[0] & 0xfff) == 0 && (v[1] & 0xfff) == 0 &&
            v[0] >= 0xf00000 && v[0] < 0xf80000 && v[1] <= 0xf80000 - v[0])
        {
            bus_window_start = v[0];
            bus_window_size = v[1];
        }
        else
        {
            kprintf("[BOOT] AGA-STORM: bus_window ignored - 4K aligned, inside $F00000-$F7FFFF only\n");
        }
    }
#endif
}

#include "frf_kick.h"
extern void frf_boot_stage(unsigned stage);
/* AmigaOS drivers find the controller through the device tree: without the node none of them starts. */
static struct { of_node_t *parent, *node; } usb_hidden[2];
static int usb_nhidden;
/* frf_usb_owner.c: the ROM's USB stack takes over, and has to find the controller. The Amiga's copy of the tree is made
 * anew at every start (boards/emu68rom.c). */
void frf_show_usb(void)
{
    while (usb_nhidden) {
        usb_nhidden--;
        usb_hidden[usb_nhidden].node->on_next = usb_hidden[usb_nhidden].parent->on_children;
        usb_hidden[usb_nhidden].parent->on_children = usb_hidden[usb_nhidden].node;
    }
}
static int frf_hide_usb(of_node_t *parent)
{
    int hidden = 0;
    if (!parent) return 0;
    for (of_node_t **link = &parent->on_children; *link; ) {
        of_property_t *c = dt_find_property(*link, "compatible");
        int usb = 0;
        for (uint32_t i = 0; c && c->op_value && i + 11 <= c->op_length; i++)
            if (__builtin_memcmp((const char *)c->op_value + i, "bcm2708-usb", 11) == 0 ||
                __builtin_memcmp((const char *)c->op_value + i, "bcm2835-usb", 11) == 0) usb = 1;
        if (usb && usb_nhidden < 2) {
            usb_hidden[usb_nhidden].parent = parent; usb_hidden[usb_nhidden++].node = *link;
            *link = (*link)->on_next; hidden++;
            continue;
        }
        hidden += frf_hide_usb(*link);
        link = &(*link)->on_next;
    }
    return hidden;
}

#if defined(FRF_BOOT_POST) && defined(FRF_PI4_XHCI_HID) && defined(FRF_VIRTUAL_AGA)
uint64_t frf_boot_ticks[9];
static inline void frf_boot_mark(unsigned i)
{
    uint64_t t;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t));
    __atomic_store_n(&frf_boot_ticks[i],t,__ATOMIC_RELEASE);
}
#else
#define frf_boot_mark(i) ((void)0)
#endif
void boot(void *dtree)
{
    uintptr_t kernel_top_virt = ((uintptr_t)boot + (KERNEL_SYS_PAGES << 21)) & ~((1 << 21)-1);
    uintptr_t pool_size = kernel_top_virt - (uintptr_t)&__bootstrap_end;
    uint64_t tmp;
    uintptr_t top_of_ram = 0;
    of_property_t *p = NULL;
    of_node_t *e = NULL;
    void *initramfs_loc = NULL;
    uintptr_t initramfs_size = 0;    
    boot_lock = 0;

    /* Get CTR_EL0 */
    __asm__ volatile("mrs %0, CTR_EL0":"=r"(globals.dcache_mask_bits));
    globals.dcache_mask_bits = 2 + ((globals.dcache_mask_bits >> 16) & 15);

    /* Enable caches and cache maintenance instructions from EL0 */
    __asm__ volatile("mrs %0, SCTLR_EL1":"=r"(tmp));
    tmp |= (1 << 2) | (1 << 12);    // Enable D and I caches
    tmp |= (1 << 26);               // Enable Cache clear instructions from EL0
    tmp &= ~0x18;                   // Disable stack alignment check
    __asm__ volatile("msr SCTLR_EL1, %0"::"r"(tmp));

    /* Set default VID memory size */
    vid_memory = 16;

    /* Initialize tlsf */
    tlsf = tlsf_init_with_memory(&__bootstrap_end, pool_size);

    /* Main tlsf is multithreaded */
    tlsf_set_flags(tlsf, TLSF_MULTITHREADING);

    /* Initialize memory management for libdeflate */
    libdeflate_set_memory_allocator(my_malloc, my_free);

    /* Parse device tree */
    dt_parse((void*)dtree);
    if (frf_hide_usb(dt_find_node("/"))) kprintf("[BOOT] USB controller belongs to the kernel, hidden from AmigaOS\n");

    e = dt_find_node("/chosen");
    if (e)
    {
        of_property_t *prop = dt_find_property(e, "bootargs");
        if (prop)
        {
            parse_cmdline(prop->op_value);
        }
    }

    /* If /emu68 node is not existing yet, create it now, otherwise it was there loaded from overlay */
    if ((e = dt_find_node("/emu68")) == NULL)
    {
        e = dt_make_node("emu68");
        dt_add_node(NULL, e);
    }
    else
    {
        /* If /emu68 has args property, parse it as if was a cmdline */
        of_property_t *prop = dt_find_property(e, "args");
        if (prop)
        {
            parse_cmdline(prop->op_value);
        }
    }
    dt_add_property(e, "idstring", &_verstring_object, strlen(_verstring_object) + 1);
    dt_add_property(e, "version", _vernumber_object, sizeof(_vernumber_object));
    dt_add_property(e, "git-hash", GIT_SHA, strlen(GIT_SHA) + 1);
    dt_add_property(e, "support", supporters, supporters_size);

    /* Marker mogućnosti za m68k goste: ova gradnja dekodira privatne LINE-F
       data-cache range opkodove (EMIT_lineF, 0xF460/0xF440 + ext riječ).
       Vrijednost = revizija mogućnosti. */
    uint32_t dcache_range_ops = 1;
    dt_add_property(e, "dcache-range-ops", &dcache_range_ops, sizeof(dcache_range_ops));

    if (frf_ppc_core) {
        if (!dt_find_property(e, "ppc-enable"))
        {
            dt_add_property(e, "ppc-enable", NULL, 0);
        }
    }

    if ((p = dt_find_property(e, "m68k-jit-size")) == NULL)
    {
        uint32_t size = KERNEL_JIT_PAGES * 2;
        dt_add_property(e, "m68k-jit-size", &size, 4);
    }

    if ((p = dt_find_property(e, "ppc-jit-size")) == NULL)
    {
#ifdef FRF_VIRTUAL_AGA
        uint32_t size = 32;             /* MB; a Pi 3 has 1 GB in all */
#else
        uint32_t size = KERNEL_JIT_PAGES * 2;
#endif
        dt_add_property(e, "ppc-jit-size", &size, 4);
    }

    int is_bcm2711 = !!dt_find_node("/scb");

    /* If /emu68/brcm-emmc does not exist yet (was not loaded from overlay) create it now with sane defaults */
    if ((e = dt_find_node("/emu68/brcm-emmc")) == NULL)
    {
        e = dt_make_node("brcm-emmc");
        dt_add_node(dt_find_node("/emu68"), e);

        uint32_t speed = 50;
#ifdef FRF_VIRTUAL_AGA
        uint32_t access = 2;                    /* as unit0=rw: the menu's settings are kept on this card */
#else
        uint32_t access = 1;
#endif
        uint32_t verbose = 0;

        /* If not injected by user, make brcm-emmc enabled on bcm2711 (Pi4, CM4, Pi400), disabled otherwise */
        if (is_bcm2711)
        {
            dt_add_property(e, "status", "okay", 5);
        }
        else
        {
            dt_add_property(e, "status", "disabled", 9);
        }
        
        dt_add_property(e, "hs-clock-mhz", &speed, 4);
        dt_add_property(e, "whole-drive-access", &access, 4);
        dt_add_property(e, "verbose", &verbose, 4);
    }

    /* If /emu68/brcm-sdhc does not exist yet (was not loaded from overlay) create it now with sane defaults */
    if ((e = dt_find_node("/emu68/brcm-sdhc")) == NULL)
    {
        e = dt_make_node("brcm-sdhc");
        dt_add_node(dt_find_node("/emu68"), e);

        uint32_t speed = 50;
#ifdef FRF_VIRTUAL_AGA
        uint32_t access = 2;                    /* as unit0=rw: the menu's settings are kept on this card */
#else
        uint32_t access = 1;
#endif
        uint32_t verbose = 0;

        /* If not injected by user, make brcm-sdhc disabled on bcm2711 (Pi4, CM4, Pi400), enabled otherwise */
        if (!is_bcm2711)
        {
            dt_add_property(e, "status", "okay", 5);
        }
        else
        {
            dt_add_property(e, "status", "disabled", 9);
        }

        dt_add_property(e, "hs-clock-mhz", &speed, 4);
        dt_add_property(e, "whole-drive-access", &access, 4);
        dt_add_property(e, "verbose", &verbose, 4);
    }

    /* Verify the unicam buffer has necessary size */
    if ((e = dt_find_node("/emu68/unicam")) != NULL)
    {
        of_property_t *sz = dt_find_property(e, "size");
        of_property_t *bp = dt_find_property(e, "bpp");
        uint32_t bpp = *(uint32_t *)bp->op_value;
        uint32_t val = *(uint32_t *)sz->op_value;
        uint32_t w = (val >> 16) & 0xffff;
        uint32_t h = val & 0xffff;
        
        /* Necessary size is width * height * depth, doubled, incase unicam fires DMA at wrong address */
        uint32_t necessary_size = ((bpp * w * h * 2) + 7) / 8;

        /* Roundup size to multiple of 2MB */
        necessary_size = (necessary_size + 2 * 1024 * 1024) & ~(2 * 1024 * 1024 - 1);

        if (unicam_size < necessary_size)
            unicam_size = necessary_size;
    }

    /*
        Provjeri postoji li /emu68/cma@0 čvor (dtoverlay=cma). Ako postoji, MMU postava će
        mu dodijeliti necacheiranu memoriju. Pobrini se da je druga 32-bitna riječ "reg" svojstva
        veličina u bajtovima (overlayev size= daje MiB), poravnata na 2M granicu. Upstream c5dd251,
        koji ovdje traži "/emu68/cma" - čvor je cma@0, pa njegov size= nikad nije bio pretvoren.
    */
    if ((e = dt_find_node("/emu68/cma@0")) != NULL)
    {
        of_property_t *op_reg = dt_find_property(e, "reg");
        if (op_reg != NULL) {
            uint32_t *reg = op_reg->op_value;
            if (reg[1] < 1024) {
                reg[1] = reg[1] << 20;
            }

            reg[1] = (reg[1] + 0x001fffff) & ~0x001fffff;
        }
    }

    /* Check /emu68/defaults node. If not yet set (through overlay), create it now */
    if ((e = dt_find_node("/emu68/defaults")) == NULL)
    {
        e = dt_make_node("defaults");
        dt_add_node(dt_find_node("/emu68"), e);
    }

    /* Fill in either compile time defaults or overriden parameters */
    if ((p = dt_find_property(e, "insn-count")) == NULL)
    {
        dt_add_property(e, "insn-count", &emu68_icnt, 4);
    }
    else
    {
        /* If value stored is 0xffffffff (uninitialized), put there emu68_icnt, whether it is changed or not */
        if (*(uint32_t *)p->op_value == 0xffffffff)
            *(uint32_t *)p->op_value = emu68_icnt;
    }

    if ((p = dt_find_property(e, "ccr-scan-depth")) == NULL)
    {
        dt_add_property(e, "ccr-scan-depth", &emu68_ccrd, 4);
    }
    else
    {
        /* If value stored is 0xffffffff (uninitialized), put there emu68_ccrd, whether it is changed or not */
        if (*(uint32_t *)p->op_value == 0xffffffff)
            *(uint32_t *)p->op_value = emu68_ccrd;
    }
    if ((p = dt_find_property(e, "branch-inline-distance")) == NULL)
    {
        dt_add_property(e, "branch-inline-distance", &emu68_irng, 4);
    }
    else
    {
        /* If value stored is 0xffffffff (uninitialized), put there emu68_ccrd, whether it is changed or not */
        if (*(uint32_t *)p->op_value == 0xffffffff)
            *(uint32_t *)p->op_value = emu68_irng;
    }

    if ((p = dt_find_property(e, "chip-slowdown-distance")) == NULL)
    {
        dt_add_property(e, "chip-slowdown-distance", &cs_dist, 4);
    }
    else
    {
        /* If value stored is 0xffffffff (uninitialized), put there emu68_ccrd, whether it is changed or not */
        if (*(uint32_t *)p->op_value == 0xffffffff)
            *(uint32_t *)p->op_value = cs_dist;
    }
#ifdef PISTORM_ANY_MODEL
    if (blitwait && dt_find_property(e, "blitter-wait") == NULL)
    {
        dt_add_property(e, "blitter-wait", NULL, 0);
    }

    if (dbf_slowdown && dt_find_property(e, "dbf-slowdown") == NULL)
    {
        dt_add_property(e, "dbf-slowdown", NULL, 0);
    }

    if (fast_page0 && dt_find_property(e, "fast-page-zero") == NULL)
    {
        dt_add_property(e, "fast-page-zero", NULL, 0);
    }

    if (chip_slowdown && dt_find_property(e, "chip-slowdown") == NULL)
    {
        dt_add_property(e, "chip-slowdown", NULL, 0);
    }

    of_node_t *diag = dt_find_node("/emu68/diag");
    if (diag == NULL)
    {
        diag = dt_make_node("diag");
        dt_add_node(dt_find_node("/emu68"), diag);
    }

    if (buptest)
    {
        of_node_t *bup = dt_find_node("/emu68/diag/buptest");
        if (bup == NULL)
        {
            bup = dt_make_node("buptest");
            dt_add_node(diag, bup);
        }

        if ((p = dt_find_property(bup, "status")) == NULL)
        {
            dt_add_property(bup, "status", "okay", 5);
        }
        else
        {
            tlsf_free(tlsf, p->op_value);
            p->op_value = tlsf_malloc(tlsf, 5);
            p->op_length = 5;
            memcpy(p->op_value, "okay", 5);
        }

        if ((p = dt_find_property(bup, "size")) == NULL)
        {
            uint32_t sz = buptest * 1024;
            dt_add_property(bup, "size", &sz, 4);
        }
        else
        {
            *(uint32_t *)p->op_value = buptest * 1024;
        }

        if ((p = dt_find_property(bup, "iterations")) == NULL)
        {
            dt_add_property(bup, "iterations", &bupiter, 4);
        }
        else
        {
            *(uint32_t *)p->op_value = bupiter;
        }
    }

    if (membench)
    {
        of_node_t *mem = dt_find_node("/emu68/diag/membench");
        if (mem == NULL)
        {
            mem = dt_make_node("membench");
            dt_add_node(diag, mem);
        }

        if ((p = dt_find_property(mem, "status")) == NULL)
        {
            dt_add_property(mem, "status", "okay", 5);
        }
        else
        {
            tlsf_free(tlsf, p->op_value);
            p->op_value = tlsf_malloc(tlsf, 5);
            p->op_length = 5;
            memcpy(p->op_value, "okay", 5);
        }

        if ((p = dt_find_property(mem, "size")) == NULL)
        {
            uint32_t sz = membench * 1024;
            dt_add_property(mem, "size", &sz, 4);
        }
        else
        {
            *(uint32_t *)p->op_value = membench * 1024;
        }

        if ((p = dt_find_property(mem, "base")) == NULL)
        {
            uint32_t sz = 0;
            dt_add_property(mem, "base", &sz, 4);
        }
        else
        {
            *(uint32_t *)p->op_value = 0;
        }
    }
#endif

    /*
        At this place we have local memory manager but no MMU set up yet. 
        Nevertheless, attempt to copy initrd image to safe location since it is not guarded in RAM
    */
    e = dt_find_node("/chosen");

    if (e)
    {
        void *image_start, *image_end;
        of_property_t *p = dt_find_property(e, "linux,initrd-start");

        if (p)
        {
            image_start = (void*)(intptr_t)BE32(((uint32_t*)p->op_value)[p->op_length >= 8 ? 1 : 0]);  /* 32 or 64 bit */
            p = dt_find_property(e, "linux,initrd-end");
            image_end = (void*)(intptr_t)BE32(((uint32_t*)p->op_value)[p->op_length >= 8 ? 1 : 0]);  /* 32 or 64 bit */

            initramfs_size = (uintptr_t)image_end - (uintptr_t)image_start;
            initramfs_loc = tlsf_malloc(tlsf, (initramfs_size + 3) & ~3);

            /* Align the length of image up to nearest 4 byte boundary */
            DuffCopy(initramfs_loc, (void*)(0xffffff9000000000 + (uintptr_t)image_start), (initramfs_size + 3)/ 4);
        }
    }

    /* Prepare MMU */
    mmu_init();

    /* Setup platform (peripherals etc) */
    platform_init();

#if defined(PISTORM)
    const uint8_t pistorm_model = pistorm_get_model();
    switch(pistorm_model)
    {
        case PISTORM_MODEL_16:
            dt_add_property(dt_find_node("/emu68"), "variant", "pistorm16", sizeof("pistorm16"));
            break;
        case PISTORM_MODEL_32:
            dt_add_property(dt_find_node("/emu68"), "variant", "pistorm32lite", sizeof("pistorm32lite"));
            break;
        default:
            dt_add_property(dt_find_node("/emu68"), "variant", "unknown", sizeof("unknown"));
            break;
    }
#elif defined(PISTORM_CLASSIC)
    const uint8_t pistorm_model = 0;
    dt_add_property(dt_find_node("/emu68"), "variant", "pistorm", sizeof("pistorm"));
#endif

#if defined(PISTORM_ANY_MODEL)
    /* Test if the image begins with gzip header. If yes, then this is the firmware blob */
    if (initramfs_size != 0 && ((uint8_t *)initramfs_loc)[0] == 0x1f && ((uint8_t *)initramfs_loc)[1] == 0x8b)
    {
        struct libdeflate_decompressor *decomp = libdeflate_alloc_decompressor();
        
        if (decomp != NULL)
        {
            void *out_buffer = tlsf_malloc(tlsf, 3*1024*1024);
            size_t in_size = 0;
            size_t out_size = 0;
            enum libdeflate_result result;

            result = libdeflate_gzip_decompress_ex(decomp, initramfs_loc, initramfs_size, out_buffer, 3*1024*1024, &in_size, &out_size);

            if (result == LIBDEFLATE_SUCCESS || result == LIBDEFLATE_SHORT_OUTPUT)
            {
                /* Shift the rest of initramfs back to original position. */
                memcpy(initramfs_loc, (void*)((uintptr_t)initramfs_loc + in_size), initramfs_size - in_size);
                initramfs_size -= in_size;
                firmware_file = out_buffer;
                firmware_size = out_size;
                tlsf_realloc(tlsf, out_buffer, out_size);
            }
            else
            {
                tlsf_free(tlsf, out_buffer);
            }

            libdeflate_free_decompressor(decomp);
        }
    }
    else
    {
        #include "../pistorm/efinix_firmware_ps32.h"
        #include "../pistorm/efinix_firmware_ps16.h"

        struct libdeflate_decompressor *decomp = libdeflate_alloc_decompressor();
        
        if (decomp != NULL)
        {
            void *out_buffer = tlsf_malloc(tlsf, 3*1024*1024);
            size_t in_size = 0;
            size_t out_size = 0;
            enum libdeflate_result result;

            switch (pistorm_model)
            {
                case PISTORM_MODEL_16:
                    result = libdeflate_gzip_decompress_ex(decomp, firmware_ps16_bin_gz, firmware_ps16_bin_gz_len, out_buffer, 3 * 1024 * 1024, &in_size, &out_size);
                    break;
                case PISTORM_MODEL_32:
                    result = libdeflate_gzip_decompress_ex(decomp, firmware_ps32_bin_gz, firmware_ps32_bin_gz_len, out_buffer, 3 * 1024 * 1024, &in_size, &out_size);
                    break;
                default:
                    result = LIBDEFLATE_BAD_DATA;
                    break;
            }

            if (result == LIBDEFLATE_SUCCESS || result == LIBDEFLATE_SHORT_OUTPUT)
            {
                firmware_file = out_buffer;
                firmware_size = out_size;
                tlsf_realloc(tlsf, out_buffer, out_size);
            }
            else
            {
                tlsf_free(tlsf, out_buffer);
            }

            libdeflate_free_decompressor(decomp);
        }
    }
#if defined(PISTORM)
    ps_efinix_setup(pistorm_model);
    ps_efinix_load(firmware_file, firmware_size);
#endif
#endif

#ifdef PISTORM_ANY_MODEL
#ifndef FRF_VIRTUAL_AGA
    ps_setup_protocol();
    ps_reset_state_machine();
#else
    kprintf("[BOOT] FRF virtual AGA: PiStorm protocol/CPLD bus startup bypassed\n");

    /* v0.9.2: physical PiStorm reset normally initializes the virtual
       autoconfig board chain as a side effect. Standalone mode deliberately
       skips that reset, so do only the virtual part here. */
    {
        extern struct ExpansionBoard *__boards_start;
        extern struct ExpansionBoard **board;
        extern int board_idx;
        board = &__boards_start;
        board_idx = 0;
        kprintf("[BOOT] FRF v0.9.2: virtual Zorro autoconfig chain connected\n");
    }
#endif
#endif

    /* Setup debug console on serial port */
    setup_serial();

    kprintf("\033[2J[BOOT] Booting %s\n", bootstrapName);
    p = dt_find_property(dt_find_node("/"), "model");
    if (p) {
        kprintf("[BOOT] Machine: %s\n", p->op_value);
    }
    kprintf("[BOOT] Boot address is %p\n", _start);

    print_build_id();

    kprintf("[BOOT] ARM stack top at %p\n", &_boot);
    kprintf("[BOOT] Bootstrap ends at %p\n", &__bootstrap_end);

    kprintf("[BOOT] Kernel args (%p)\n", dtree);

#ifdef EMU68_ENABLE_DISASM
    disasm_init();
#endif

    e = dt_find_node("/memory");

    if (e)
    {
        of_property_t *p = dt_find_property(e, "reg");
        uint32_t *range = p->op_value;
        int size_cells = dt_get_property_value_u32(e, "#size-cells", 1, TRUE);
        int address_cells = dt_get_property_value_u32(e, "#address-cells", 1, TRUE);
        int block_size = 4 * (size_cells + address_cells);
        int block_count = p->op_length / block_size;
        int block_top = 0;

        top_of_ram = 0;

        for (int block=0; block < block_count; block++)
        {
            if (sys_memory[block].mb_Base + sys_memory[block].mb_Size > top_of_ram)
            {
                block_top = block;
                top_of_ram = sys_memory[block].mb_Base + sys_memory[block].mb_Size;
            }
            
            range += block_size / 4;
        }

        if (vid_base)
        {
            kprintf("[BOOT] VC4 framebuffer memory: %p-%p (%d MiB)\n", 
                vid_base,
                vid_base + (vid_memory << 20) - 1, 
                vid_memory);
        }

        if (unicam_base)
        {
            kprintf("[BOOT] Unicam framebuffer memory: %p-%p (%d MiB)\n", 
                unicam_base,
                unicam_base + unicam_size - 1, 
                unicam_size >> 20);
        }

        of_property_t *cma_reg = dt_find_property(dt_find_node("/emu68/cma@0"), "reg");
        if (cma_reg && ((uint32_t *)cma_reg->op_value)[0])
        {
            uint32_t *reg = cma_reg->op_value;
            kprintf("[BOOT] CMA memory: %p-%p (%d MiB)\n", 
                (void *)(uintptr_t)reg[0],
                (void *)(uintptr_t)(reg[0] + reg[1] - 1), 
                reg[1] >> 20);
        }

        intptr_t kernel_new_loc = top_of_ram - (KERNEL_RSRVD_PAGES << 21);
        intptr_t kernel_old_loc = mmu_virt2phys((intptr_t)_boot) & 0x7fffe00000;

        sys_memory[block_top].mb_Size -= (KERNEL_RSRVD_PAGES << 21);

        range = p->op_value;
        top_of_ram = 0;
        for (int block=0; block < block_count; block++)
        {
            uintptr_t size = sys_memory[block].mb_Size;

            for (int i=0; i < size_cells; i++)
            {
                range[address_cells + size_cells - 1 - i] = BE32(size);
                size >>= 32;
            }
            
            range += block_size / 4;
            
            kprintf("[BOOT] System memory: %p-%p (%d MiB)\n", 
                    sys_memory[block].mb_Base,
                    sys_memory[block].mb_Base + sys_memory[block].mb_Size - 1, 
                    sys_memory[block].mb_Size >> 20);
            
            if (sys_memory[block].mb_Base < 0xf2000000)
            {
                uint64_t size = sys_memory[block].mb_Size;

                if (limit_2g)
                {
                    if (sys_memory[block].mb_Base + size > 0x80000000)
                    {
                        size = 0x80000000 - sys_memory[block].mb_Base;
                    }
                }
                else
                {
                    if (sys_memory[block].mb_Base + size > 0xf2000000)
                    {
                        size = 0xf2000000 - sys_memory[block].mb_Base;
                    }
                }

                mmu_map(sys_memory[block].mb_Base, sys_memory[block].mb_Base, size,
                        MMU_ACCESS | MMU_ISHARE | MMU_ATTR_CACHED, 0);

                if (sys_memory[block].mb_Base + size > top_of_ram)
                {
                    top_of_ram = sys_memory[block].mb_Base + size;
                }
            }
        }

        /* Make a hole for 0xdeadbeef */
        mmu_map(0xdeadbeef & ~4095, 0xdeadbeef & ~4095, 4096, 0, 0);

        /* dtoverlay=cma: necacheirana memorija koju AmigaOS klijenti dijele s VideoCoreom (cma.resource),
           ponovno tražena - kernel se od tada pomaknuo */
        cma_reg = dt_find_property(dt_find_node("/emu68/cma@0"), "reg");
        if (cma_reg && ((uint32_t *)cma_reg->op_value)[0])
        {
            uint32_t *reg = cma_reg->op_value;
            mmu_map(reg[0], reg[0], reg[1], MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_ATTR_UNCACHED, 0);
        }

        if (vid_base) {
            uint32_t reg[] = {
                vid_base, vid_memory * 1024*1024
            };
            dt_add_property(dt_find_node("/emu68"), "vc4-mem", reg, 8);

            mmu_map(vid_base, vid_base, vid_memory * 1024*1024, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_ATTR_WRITETHROUGH, 0);
        }

        if (unicam_base) {
            uint32_t reg[] = { 
                (uint32_t)unicam_base, (uint32_t)unicam_size
            };
            dt_add_property(dt_find_node("/emu68"), "unicam-mem", reg, 8);

            mmu_map(unicam_base, unicam_base, unicam_size, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_ATTR_WRITETHROUGH, 0);
        }

#ifdef AGA_PISTORM
        if (aga_chip_base) {
            kprintf("[BOOT] AGA chip RAM: %p-%p (%s)\n", aga_chip_base, aga_chip_base + aga_chip_size - 1,
                    aga_mode ? "mapped at 68k address 0" : "sandbox, mapped on demand");
            /* ARM-strana identity mapping (chipset jezgra), zatim 68k pogled na adresi 0 */
            mmu_map(aga_chip_base, aga_chip_base, aga_chip_size, MMU_ACCESS | MMU_ISHARE | MMU_ATTR_CACHED, 0);
            /* output frames uncached: the chipset core streams each finished
               line into them and the HVS reads them - nothing wants the cache,
               and on a Pi 3 900 KB a frame through the shared L2 evicted
               everything the core itself needed (PMU, 2026-09-14) */
            mmu_map(aga_chip_base + aga_chip_size, aga_chip_base + aga_chip_size, AGA_FB_RESERVE, MMU_ACCESS | MMU_ISHARE | MMU_ATTR_UNCACHED, 0);
            /* the 2 MB guard mmu.c leaves below chip RAM is nobody's. Its top
               64 KB carries the diagnostics across a soft reset - on a classic
               PiStorm that reboots the Pi. Reached through the kernel's own
               1:1 map of physical RAM, NOT an mmu_map of it: mmu_map dumps
               every address below 2^48 into TTBR0, which is the 68k's address
               space, and Emu68 maps the 68k's fast RAM there 1:1. An identity
               map of the guard put 2 MB of RAM in the 68k's view right on top
               of its fast RAM, on addresses that used to fault. Worms: The
               Director's Cut and Synergy died within seconds of starting with
               that in. Cached in this map; aga_diag_persist cleans it to RAM
               before the watchdog fires. NOT cleared, on purpose. */
            /* the kept session first: when there is one, its chip RAM is the
               other half of the snapshot (agastat PREVSNAP) and is left as it
               is - in sandbox mode nothing reads it before the next entry
               copies the real chip RAM over it anyway */
            aga_diag_persist_setup((void *)(0xffffff9000000000ULL + aga_chip_base - AGA_PERSIST_SIZE));
            if (aga_mode || !aga_diag_have_prev())
                memset((void *)aga_chip_base, 0, aga_chip_size);
            memset((void *)(aga_chip_base + aga_chip_size), 0, AGA_FB_RESERVE);
            /* FRF v0.10.15 COHERENT-MMU: standalone Chip RAM MUST stay behind the
               abort-handler path. A direct MMU map would let JIT loads/stores
               bypass the 7 MHz bus governor completely. Ignore aga.mmu in
               machine mode; Fast/Z3 RAM remains directly mapped and fast. */
            if (aga_mode && aga_use_mmu) {
                kprintf("[BOOT] CHIP7: aga.mmu ignored in standalone mode; Chip RAM governed at 7 MHz\n");
                aga_use_mmu = 0;
            }
            aga_glue_init((uint8_t *)aga_chip_base, aga_chip_size,
                          (uint8_t *)(aga_chip_base + aga_chip_size), aga_chip_base + aga_chip_size, 0, aga_mode);
            if (aga_mode && !aga_use_mmu) aga_chip_redirect = 1;
        }
#endif

        uint32_t m68k_jit_size = dt_get_property_value_u32(dt_find_node("/emu68"), "m68k-jit-size", 0, FALSE) << 20;
        uint32_t ppc_jit_size = dt_get_property_value_u32(dt_find_node("/emu68"), "ppc-jit-size", 0, FALSE) << 20;

        globals.m68k_jit_virt_base = (void*)0xffffffe000000000ULL;
        mmu_map((uintptr_t)globals.m68k_jit_phys_base, (uintptr_t)globals.m68k_jit_virt_base, m68k_jit_size, MMU_ACCESS | MMU_ISHARE | MMU_ATTR_CACHED, 0);
        mmu_map((uintptr_t)globals.m68k_jit_phys_base, (uintptr_t)globals.m68k_jit_virt_base | 0x0000001000000000ULL, m68k_jit_size, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);

        jit_tlsf = tlsf_init_with_memory((void*)globals.m68k_jit_virt_base, m68k_jit_size);

        /* If PPC was enabled, create proper MMU map here */
        if (dt_find_property(dt_find_node("/emu68"), "ppc-enable"))
        {
            globals.ppc_jit_virt_base = (void*)0xffffffe200000000ULL;
            mmu_map((uintptr_t)globals.ppc_jit_phys_base, (uintptr_t)globals.ppc_jit_virt_base, ppc_jit_size, MMU_ACCESS | MMU_ISHARE | MMU_ATTR_CACHED, 0);
            mmu_map((uintptr_t)globals.ppc_jit_phys_base, (uintptr_t)globals.ppc_jit_virt_base | 0x0000001000000000ULL, ppc_jit_size, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
        }

        /* If user requests scsi.device to be disabled, do it now */
        if (dt_find_property(dt_find_node("/emu68"), "disable-scsi"))
        {
            globals.scsi_disable = 1;
        }

        /* Check if PAL/NTSC overrides are set */
        of_node_t *emu = dt_find_node("/emu68");
        if (dt_find_property(emu, "beamcon0-pal-clear")) {
            globals.beamcon0_pal_clear = 1;
        }
        else if (dt_find_property(emu, "beamcon0-pal-set")) {
            globals.beamcon0_pal_set = 1;
        }

        kprintf("[BOOT] Local memory pools:\n");
        kprintf("[BOOT]    SYS:        %p - %p (size: %5d KiB)\n", &__bootstrap_end, kernel_top_virt - 1, pool_size / 1024);
        kprintf("[BOOT]    JIT (m68k): %p - %p (size: %5d KiB)\n", globals.m68k_jit_virt_base,
                    globals.m68k_jit_virt_base + m68k_jit_size - 1, m68k_jit_size / 1024);
        if (globals.ppc_jit_virt_base) {
            kprintf("[BOOT]    JIT (ppc):  %p - %p (size: %5d KiB)\n", globals.ppc_jit_virt_base,
                    globals.ppc_jit_virt_base + ppc_jit_size - 1, ppc_jit_size / 1024);
        }

        kprintf("[BOOT] Moving kernel from %p to %p\n", (void*)kernel_old_loc, (void*)kernel_new_loc);
        kprintf("[BOOT] Top of RAM (32bit): %08x\n", top_of_ram);

        /*
            Copy the kernel memory block from origin to new destination, use the top of
            the kernel space which is a 1:1 map of first 4GB region, uncached
        */
        arm_flush_cache((uintptr_t)_boot & 0xffffff8000000000, KERNEL_SYS_PAGES << 21);

        /*
            We use routine in assembler here, because we will move both kernel code *and* stack.
            Playing with C code without knowledge what will happen to the stack after move is ready
            can result in funny Heisenbugs...
        */
        move_kernel(kernel_old_loc, kernel_new_loc);

        kprintf("[BOOT] Kernel moved, MMU tables updated\n");

        uint64_t TTBR0, TTBR1;

        __asm__ volatile("mrs %0, TTBR0_EL1; mrs %1, TTBR1_EL1":"=r"(TTBR0), "=r"(TTBR1));

        kprintf("[BOOT] MMU tables at %p and %p\n", TTBR0, TTBR1);

        const uint32_t tlb_flusher[] = {
            LE32(0xd5033b9f),       // dsb   ish
            LE32(0xd5033b9f),       // dsb   ish
            LE32(0xd5033b9f),       // dsb   ish
            LE32(0xd508831f),       // tlbi  vmalle1is
            LE32(0xd5033f9f),       // dsb   sy
            LE32(0xd5033fdf),       // isb
            LE32(0xd508831f),       // tlbi  vmalle1is
            LE32(0xd5033f9f),       // dsb   sy
            LE32(0xd5033fdf),       // isb
            LE32(0xd65f03c0)        // ret
        };

        void *addr = tlsf_malloc_aligned(jit_tlsf, 4*10, 4096);
        void (*flusher)() = (void (*)())((uintptr_t)addr | 0x1000000000);
        DuffCopy(addr, tlb_flusher, 10);
        arm_flush_cache((uintptr_t)addr, 4*10);
        arm_icache_invalidate((uintptr_t)flusher, 4*10);
        flusher();
        tlsf_free(jit_tlsf, addr);

        kprintf("[BOOT] TLB invalidated\n");
    }

    extern void (*__init_start)();
    void (**InitFunctions)() = &__init_start;
    while(*InitFunctions)
    {
        kprintf("[BOOT] Calling init function @ %p\n", *InitFunctions);
        (*InitFunctions)();
        InitFunctions++;
    }

    intc_global_init();

    while(__atomic_test_and_set(&boot_lock, __ATOMIC_ACQUIRE)) __asm__ volatile("yield");
    kprintf("[BOOT] Waking up CPU 1\n");
    temp_stack = (uintptr_t)tlsf_malloc(tlsf, 65536) + 65536;
    *(uint64_t *)0xffffff90000000e0 = LE64(mmu_virt2phys((intptr_t)_secondary_start));
    clear_entire_dcache();
        
    kprintf("[BOOT] Boot address set to %p, stack at %p\n", LE64(*(uint64_t*)0xffffff90000000e0), temp_stack);

    __asm__ volatile("sev");

    while(__atomic_test_and_set(&boot_lock, __ATOMIC_ACQUIRE)) { __asm__ volatile("yield"); }

    kprintf("[BOOT] Waking up CPU 2\n");
    temp_stack = (uintptr_t)tlsf_malloc(tlsf, 65536) + 65536;
    *(uint64_t *)0xffffff90000000e8 = LE64(mmu_virt2phys((intptr_t)_secondary_start));
    clear_entire_dcache();
        
    kprintf("[BOOT] Boot address set to %p, stack at %p\n", LE64(*(uint64_t*)0xffffff90000000e8), temp_stack);

    __asm__ volatile("sev");

    while(__atomic_test_and_set(&boot_lock, __ATOMIC_ACQUIRE)) { __asm__ volatile("yield"); }

    kprintf("[BOOT] Waking up CPU 3\n");
    temp_stack = (uintptr_t)tlsf_malloc(tlsf, 65536) + 65536;
    *(uint64_t *)0xffffff90000000f0 = LE64(mmu_virt2phys((intptr_t)_secondary_start));
    clear_entire_dcache();
        
    kprintf("[BOOT] Boot address set to %p, stack at %p\n", LE64(*(uint64_t*)0xffffff90000000f0), temp_stack);

    __asm__ volatile("sev");

    while(__atomic_test_and_set(&boot_lock, __ATOMIC_ACQUIRE)) { __asm__ volatile("yield"); }

    __atomic_clear(&boot_lock, __ATOMIC_RELEASE);

    __asm__ volatile("msr VBAR_EL1, %0"::"r"((uintptr_t)&__vectors_start));
    kprintf("[BOOT] VBAR set to %p\n", (uintptr_t)&__vectors_start);

    __asm__ volatile("mrs %0, CNTFRQ_EL0":"=r"(tmp));
    kprintf("[BOOT] Timer frequency: %d kHz\n", (tmp + 500) / 1000);

    __asm__ volatile("mrs %0, PMCR_EL0":"=r"(tmp));
    tmp |= 5; // Enable event counting and reset cycle counter
    __asm__ volatile("msr PMCR_EL0, %0; isb"::"r"(tmp));
    kprintf("[BOOT] PMCR=%08x\n", tmp);
    tmp = 0x80000000; // Enable cycle counter
    __asm__ volatile("msr PMCNTENSET_EL0, %0; isb"::"r"(tmp));

    if (debug_cnt)
    {
        uint64_t tmp;
        kprintf("[BOOT] Performance counting requested\n");
        
        __asm__ volatile("mrs %0, PMCR_EL0":"=r"(tmp));
        kprintf("[BOOT] Number of counters implemented: %d\n", (tmp >> 11) & 31);

        kprintf("[BOOT] Enabling performance counters\n");
        tmp |= 3;
        __asm__ volatile("msr PMCR_EL0, %0; isb"::"r"(tmp));

        __asm__ volatile("mrs %0, PMCR_EL0":"=r"(tmp));
        kprintf("[BOOT] PMCR=%08x\n", tmp);

        __asm__ volatile("mrs %0, PMCEID0_EL0":"=r"(tmp));
        kprintf("[BOOT] PMCEID0=%08x\n", tmp);

        tmp = 0x00000000;
        __asm__ volatile("msr PMEVTYPER0_EL0, %0; isb"::"r"(tmp));
        __asm__ volatile("msr PMEVTYPER2_EL0, %0; isb"::"r"(tmp));
        __asm__ volatile("msr PMEVTYPER1_EL0, %0; isb"::"r"(tmp));
        __asm__ volatile("msr PMEVTYPER3_EL0, %0; isb"::"r"(tmp));
        __asm__ volatile("msr PMINTENSET_EL1, %0; isb"::"r"(5));

        __asm__ volatile("mrs %0, PMCNTENSET_EL0; isb":"=r"(tmp));
        tmp |= 15;
        __asm__ volatile("msr PMCNTENSET_EL0, %0; isb"::"r"(tmp));

        __asm__ volatile("mrs %0, PMCNTENSET_EL0":"=r"(tmp));
        kprintf("[BOOT] PMCNTENSET=%08x\n", tmp);
    }

    platform_post_init();

#ifndef PISTORM_ANY_MODEL
    if (initramfs_loc != NULL && initramfs_size != 0)
    {
        void *image_start, *image_end;
        void *fdt = (void*)(top_of_ram - ((dt_total_size() + 4095) & ~4095));
        memcpy(fdt, dt_fdt_base(), dt_total_size());
        top_of_ram -= (dt_total_size() + 4095) & ~4095;

        if (initramfs_loc)
        {
            image_start = initramfs_loc;
            image_end = (void*)((intptr_t)initramfs_loc + initramfs_size);
            uint32_t magic = BE32(*(uint32_t*)image_start);
            void *ptr = NULL;

            if (magic == 0x3f3)
            {
                kprintf("[BOOT] Loading HUNK executable from %p-%p\n", image_start, image_end);
                int sz = GetHunkFileSize(image_start);
                top_of_ram -= sz;
                top_of_ram &= ~0x1fffff;
                top_of_ram -= 8;

                void *hunks = LoadHunkFile(image_start, (void*)top_of_ram, NULL);
                (void)hunks;
                ptr = (void *)((intptr_t)hunks + 4);
            }
            else if (magic == 0x7f454c46)
            {
                uint32_t rw, ro;
                if (GetElfSize(image_start, &rw, &ro))
                {
                    rw = (rw + 4095) & ~4095;
                    ro = (ro + 4095) & ~4095;

                    top_of_ram -= rw + ro;
                    top_of_ram &= ~0x1fffff;

                    kprintf("[BOOT] Loading ELF executable from %p-%p to %p\n", image_start, image_end, top_of_ram);
                    ptr = LoadELFFile(image_start, (void*)top_of_ram);
                }
            }

            /* Fixup local device tree to exclude memory regions which souldn't be there */
            e = dt_find_node("/memory");
            of_property_t *p = dt_find_property(e, "reg");
            /* Range starts at the copied device tree */
            uint32_t *range = (uint32_t *)((uintptr_t)fdt + ((uintptr_t)p->op_value - (uintptr_t)dt_fdt_base()));
            int size_cells = dt_get_property_value_u32(e, "#size-cells", 1, TRUE);
            int address_cells = dt_get_property_value_u32(e, "#address-cells", 1, TRUE);
            int block_size = (size_cells + address_cells);
            int block_count = p->op_length / (4 * block_size);

            kprintf("[BOOT] Adjusting memory blocks\n");
            for (int b = 0; b < block_count; b++)
            {
                uintptr_t base = 0;
                uintptr_t size = 0;

                for (int j=0; j < address_cells; j++)
                {
                    base = (base << 32) | range[b * block_size + j];
                }
                for (int j=0; j < size_cells; j++)
                {
                    size = (size << 32) | range[b * block_size + address_cells + j];
                }

                kprintf("[BOOT]   %p - %p ", base, base + size - 1);

                if (base + size < top_of_ram)
                {
                    kprintf("OK\n");
                }
                else if (base < top_of_ram)
                {
                    if (base + size <= top_of_ram)
                    {
                        kprintf("OK\n");
                    }
                    else
                    {
                        size = top_of_ram - base;
                        kprintf("Trimming to %p - %p\n", base, base + size - 1);

                        for (int j=size_cells-1; j >= 0; j--)
                        {
                            range[b * block_size + address_cells + j] = size;
                            size >>= 32;
                        }
                    }
                }
                else
                {
                    kprintf("Out of range. Removing\n");
                    for (int j=0; j < size_cells + address_cells; j++)
                    {
                        range[b*block_size + j] = 0;
                    }
                }
            }

            tlsf_free(tlsf, initramfs_loc);

            if (ptr) {
                if (GetELFMachine() == 20) {
                    /* Fire PPC */
                    extern spinlock_t PPCStart;
                    extern uint32_t ppc_boot_addr;
                    ppc_boot_addr = (uint32_t)(uintptr_t)ptr;
                    spinlock_release(&PPCStart);
                }
                else
                {
                    M68K_StartEmu(ptr, fdt);
                }
            }
                
            
            while(1) __asm__ volatile("wfi");
        }
        else
        {
            dt_dump_tree();
            kprintf("[BOOT] No executable to run...\n");
        }
    }

#else

    if (rom_copy != 0)
    {
        kprintf("[BOOT] %dk ROM copy requested\n", rom_copy);

        /* If ROM copy was requested, pull the 512K no matter what. On 256K kickstarts this will pull shadow copy too */
        for (int i=0; i < 524288; i+=4)
        {
            *(uint32_t *)(0xffffff9000f80000 + i) = ps_read_32(0xf80000 + i);
        }
        mmu_map(0xf80000, 0xf80000, 524288, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);

        /* For larger ROMs copy also 512K from 0xe00000 (1M) and 0xa80000, 0xb00000 (2M) */ 
        if (rom_copy == 1024)
        {
            for (int i=0; i < 524288; i+=4)
            {
                *(uint32_t *)(0xffffff9000e00000 + i) = ps_read_32(0xe00000 + i);
            }

            mmu_map(0xe00000, 0xe00000, 524288, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
        }
        else if (rom_copy == 2048)
        {
            for (int i=0; i < 524288; i+=4)
            {
                *(uint32_t *)(0xffffff9000e00000 + i) = ps_read_32(0xe00000 + i);
            }
            for (int i=0; i < 524288; i+=4)
            {
                *(uint32_t *)(0xffffff9000a80000 + i) = ps_read_32(0xa80000 + i);
            }
            for (int i=0; i < 524288; i+=4)
            {
                *(uint32_t *)(0xffffff9000b00000 + i) = ps_read_32(0xb00000 + i);
            }

            mmu_map(0xa80000, 0xa80000, 524288, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
            mmu_map(0xb00000, 0xb00000, 524288, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
            mmu_map(0xe00000, 0xe00000, 524288, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
        }
        else
        {
            /* For 512K or lower create shadow rom at 0xe00000 */
            mmu_map(0xf80000, 0xe00000, 524288, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
        }
    }
    else if (initramfs_loc != NULL && initramfs_size != 0)
    {
        extern uint32_t rom_mapped;
        uintptr_t frf_rom_size = initramfs_size;
#ifdef FRF_VIRTUAL_AGA
        const uint8_t *frf_boot_adf = NULL;
        uint32_t frf_boot_adf_size = 0;
        if (initramfs_size == (524288u + 901120u) ||
            initramfs_size == (524288u + 1802240u)) {
            frf_rom_size = 524288u;
            frf_boot_adf = (const uint8_t *)initramfs_loc + 524288u;
            frf_boot_adf_size = (uint32_t)(initramfs_size - 524288u);
            kprintf("[BOOT] FRF v0.8.1: concatenated SD boot blob: ROM=512K DF0=%d bytes\n",
                    frf_boot_adf_size);
        }
#endif

        frf_kick_boot((const uint8_t *)initramfs_loc, (uint32_t)frf_rom_size);
        rom_mapped = 1;
#ifdef FRF_VIRTUAL_AGA
        if (frf_boot_adf && frf_boot_adf_size) {
            int dr = aga_boot_insert_adf(0, frf_boot_adf, frf_boot_adf_size, 1);
            kprintf("[BOOT] FRF v0.8.1: SD DF0 insert rc=%d\n", dr);
        }
#endif

        tlsf_free(tlsf, initramfs_loc);
    }

    /* AGA-STORM: bus prozor iz ROM kopije - nemapiran, 68kovi
       pristupi tamo idu na Amiga sabirnicu, kao s ROM-om od 512K */
    if (bus_window_size != 0)
    {
        mmu_unmap(bus_window_start, bus_window_size);
        kprintf("[BOOT] AGA-STORM: bus window %x-%x left to the Amiga bus\n",
                bus_window_start, bus_window_start + bus_window_size - 1);
    }

#endif

    if (0)
    {
        uint64_t cnt1, cnt2;
        const uint64_t iter_count = 1000000;
        uint64_t calib = 0;
        uint64_t tmp=0, res;
        __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt1));
        for (uint64_t i=0; i < iter_count; i++) __asm__ volatile("");
        __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt2));
        calib = cnt2 - cnt1;
        kprintf("Calibration loop took %lld cycles, %f cycle per iteration\n", (cnt2 - cnt1), (double)(cnt2-cnt1) / (double)iter_count);

        __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt1));
        for (uint64_t i=0; i < iter_count; i++)
            __asm__ volatile("mrs %1, nzcv; bfxil %0, %1, 28, 4; bic %0, %0, #3":"=r"(res):"r"(tmp));
        __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt2));

        kprintf("Test took %lld cycles, %f cycle per iteration\n", (cnt2 - cnt1 - calib), (double)(cnt2-cnt1 - calib) / (double)iter_count);

        __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt1));
        for (uint64_t i=0; i < iter_count; i++)
            __asm__ volatile("mrs %1, nzcv; ror %1, %1, #30; bfi %0, %1, #2, #2":"=r"(res):"r"(tmp));
        __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt2));

        kprintf("Test took %lld cycles, %f cycle per iteration\n", (cnt2 - cnt1 - calib), (double)(cnt2-cnt1 - calib) / (double)iter_count);

        __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt1));
        for (uint64_t i=0; i < iter_count; i++)
            __asm__ volatile("mrs %1, nzcv; bic %0, %0, #3; lsr %1, %1, 28; and %1, %1, #0xc; orr %0, %0, %1":"=r"(res):"r"(tmp));
        __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt2));

        kprintf("Test took %lld cycles, %f cycle per iteration\n", (cnt2 - cnt1 - calib), (double)(cnt2-cnt1 - calib) / (double)iter_count);

    }

    if (dt_find_property(dt_find_node("/emu68/diag"), "dump-device-tree")) {
        dt_dump_tree();
    }

#ifdef PISTORM_ANY_MODEL
    if (recalc_checksum) {
        amiga_checksum((void*)0xffffff9000f80000, 524288, 524288-24, 1);
    }

    of_node_t *n = dt_find_node("/emu68/diag/buptest");
    if (n != NULL)
    {
        of_property_t * prop = dt_find_property(n, "status");
        if (prop && strcmp(prop->op_value, "okay") == 0)
        {
            uint32_t size = dt_get_property_value_u32(n, "size", 256, 0);
            uint32_t iter = dt_get_property_value_u32(n, "iterations", 1, 0);
            kprintf("[BOOT] Calling buptest with size %d and iterations %d\n", size, iter);
            ps_buptest(size, iter);
        }
    }
    

    n = dt_find_node("/emu68/diag/membench");
    if (n != NULL)
    {
        of_property_t * prop = dt_find_property(n, "status");
        if (prop && strcmp(prop->op_value, "okay") == 0)
        {
            uint32_t size = dt_get_property_value_u32(n, "size", 256, 0);
            kprintf("[BOOT] Calling membench with size %d\n", size);
            ps_memtest(size / 1024);
        }

    }

    /* If fast_page_zero is enabled, map first 4K to ROM directly (Overlay active) */
    if (dt_find_property(dt_find_node("/emu68/defaults"), "fast-page-zero"))
    {
        mmu_map(0xf80000, 0x0, 4096, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
    }
#endif

#ifdef FRF_VIRTUAL_AGA
    extern uint32_t rom_mapped;
    if (rom_mapped && aga_chip_base) {
        extern uint32_t overlay;
        overlay = 1;
        mmu_map(0x00f80000u, 0x000000u, 0x00080000u,
                MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 |
                MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
        __asm__ volatile("dsb ish; isb" ::: "memory");
        kprintf("[BOOT] FRF virtual AGA: reset overlay ROM -> $000000-$07ffff\n");
    }
#endif
#if defined(FRF_USB_HOST) && defined(FRF_VIRTUAL_AGA)
    {
        /* CPU1 must not race CPU0 through early firmware mailbox operations. */
        extern volatile uint8_t frf_usb_host_start_allowed;
        extern void frf_boot_stage(unsigned stage);
        frf_boot_stage(2);
        __atomic_store_n(&frf_usb_host_start_allowed, 1u, __ATOMIC_RELEASE);
        __asm__ volatile("sev" ::: "memory");
#ifdef FRF_USB_DIAG_HOLD
        /* R9 diagnostic-only firmware: CPU1 still owns the live host.
           Keep CPU0 out of AmigaOS, graphics takeover and guest input so
           the POST can display real USB state indefinitely. This cannot
           accidentally activate in the normal production build. */
        for (;;) { __asm__ volatile("yield" ::: "memory"); }
#endif
        extern volatile uint8_t frf_usb_boot_ready;
        extern volatile uint8_t frf_usb_mouse_present;
        extern volatile uint8_t frf_usb_mouse_seen;
        extern volatile uint8_t frf_usb_mouse_buttons;
        uint64_t f, t0, now;
        __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(f));
        __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(t0));
        do {
            __asm__ volatile("yield");
            __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(now));
        } while (!__atomic_load_n(&frf_usb_boot_ready, __ATOMIC_ACQUIRE)
#ifdef FRF_USB_NATIVE_DWC2
                 && (now - t0) < f * 18u);
#else
                 && (now - t0) < f * 6u);
#endif
        frf_boot_stage(3);
        __asm__ volatile("dmb ish" ::: "memory");
        kprintf("[BOOT] USB gate: ready=%u mouse=%u seen=%u buttons=%02x\n",
                (unsigned)frf_usb_boot_ready,
                (unsigned)frf_usb_mouse_present,
                (unsigned)frf_usb_mouse_seen,
                (unsigned)frf_usb_mouse_buttons);
    }
#endif
#ifdef FRF_VIRTUAL_AGA
    {
        extern struct ExpansionBoard *__boards_start;
        extern struct ExpansionBoard **board;
        extern int board_idx;
        board = &__boards_start;
        board_idx = 0;
    }
#endif
#if defined(FRF_USB_HOST) && defined(FRF_VIRTUAL_AGA)
    {
        /* Give keyboard HID a brief boot-time window for Ctrl+Shift+F12.
           Keyboard is already enumerated by the USB boot gate above. */
        uint64_t begin, now, hz;
        __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(begin));
        __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(hz));
        do {
            __asm__ volatile("yield");
            __asm__ volatile("mrs %0, CNTVCT_EL0" : "=r"(now));
        } while ((now - begin) < hz * 2u);
        extern void frf_usb_guest_start(void);
        frf_usb_guest_start();
        frf_boot_stage(4);
    }
#endif
#if defined(FRF_USB_HOST) && defined(FRF_VIRTUAL_AGA)
    {
        extern void frf_boot_stage(unsigned stage);
        frf_boot_stage(5);
        kprintf("[BOOT] FRF USB-SYNC: entering M68K_StartEmu now\n");
    }
#endif
#if defined(FRF_PI4_XHCI_HID) && defined(FRF_VIRTUAL_AGA)
    /* R76: release CPU1 only after Pi4 MMU, GPU and ROM startup have all
     * completed; no USB enumeration waits on CPU0. The fast R75 68k launch
     * is preserved and no PCIe requests run during early firmware setup. */
    {
        extern volatile uint8_t frf_usb_host_start_allowed;
        frf_boot_mark(5);
        __atomic_store_n(&frf_usb_host_start_allowed,1u,__ATOMIC_RELEASE);
        __asm__ volatile("dmb ish; sev" ::: "memory");
        kprintf("[R76] Pi4 USB worker released on CPU1; Amiga boot is non-blocking\n");
    }
#endif
    /* R158B: restore R157E readiness gate for comparable timing
     * and populated POST. Record each milestone without serial logging. */
#if defined(FRF_BOOT_POST) && defined(FRF_PI4_XHCI_HID) && defined(FRF_VIRTUAL_AGA)
    {
        extern volatile uint8_t frf_usb_boot_ready;
        extern void frf_boot_post_devices(void);
        extern void frf_boot_post_finish(void);
        uint64_t hz, begin, now, hold;
        __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
        __asm__ volatile("mrs %0, cntvct_el0" : "=r"(begin));
        if (hz && hz < 2000000000ull) {
            do {
                __asm__ volatile("yield");
                __asm__ volatile("mrs %0, cntvct_el0" : "=r"(now));
            } while (!__atomic_load_n(&frf_usb_boot_ready, __ATOMIC_ACQUIRE)
                     && (now - begin) < hz * 14u);
            frf_boot_mark(7);
            frf_boot_post_devices();
            __asm__ volatile("mrs %0, cntvct_el0" : "=r"(hold));
            do {
                __asm__ volatile("yield");
                __asm__ volatile("mrs %0, cntvct_el0" : "=r"(now));
            } while ((now - hold) < hz * 2u);
        }
        frf_boot_mark(8);
        { extern void frf_usb_guest_start(void); frf_usb_guest_start(); }   /* F12 and Ctrl+Shift+F12 up to here */
        frf_boot_post_finish();
    }
#endif
#ifdef FRF_VIRTUAL_AGA
    frf_machine_boot();
    {   /* "usb.neptune" in cmdline.txt; with F12 held the menu comes first, and it needs our keyboard */
        extern int frf_native_boot_menu_asked(void);
        extern void frf_usb_owner_apply(void);
        if (!frf_native_boot_menu_asked()) frf_usb_owner_apply();
    }
#endif
    M68K_StartEmu(0, NULL);

    while(1) __asm__ volatile("wfe");
}


void M68K_LoadContext(struct M68KState *ctx)
{
    __asm__ volatile("mov "CTX_POINTER_ASM", %0\n"::"r"(ctx));

    __asm__ volatile("mov "REG_USP_ASM", %w0"::"r"(ctx->USP));
    __asm__ volatile("mov "REG_MSP_ASM", %w0"::"r"(ctx->MSP));
    __asm__ volatile("mov "REG_ISP_ASM", %w0"::"r"(ctx->ISP));
    __asm__ volatile("mov "CTX_INSN_COUNT_ASM", %0"::"r"(ctx->INSN_COUNT));
    __asm__ volatile("mov "REG_CACR_ASM", %w0"::"r"(ctx->CACR));
    __asm__ volatile("mov "REG_FPSR_ASM", %w0"::"r"(ctx->FPSR));
    __asm__ volatile("mov "REG_FPIAR_ASM", %w0"::"r"(ctx->FPIAR));
    __asm__ volatile("mov "REG_FPCR_ASM", %w0"::"r"(ctx->FPCR));

    __asm__ volatile("ldp w%0, w%1, %2"::"i"(REG_D0),"i"(REG_D1),"m"(ctx->D[0].u32));
    __asm__ volatile("ldp w%0, w%1, %2"::"i"(REG_D2),"i"(REG_D3),"m"(ctx->D[2].u32));
    __asm__ volatile("ldp w%0, w%1, %2"::"i"(REG_D4),"i"(REG_D5),"m"(ctx->D[4].u32));
    __asm__ volatile("ldp w%0, w%1, %2"::"i"(REG_D6),"i"(REG_D7),"m"(ctx->D[6].u32));

    __asm__ volatile("ldp w%0, w%1, %2"::"i"(REG_A0),"i"(REG_A1),"m"(ctx->A[0].u32));
    __asm__ volatile("ldp w%0, w%1, %2"::"i"(REG_A2),"i"(REG_A3),"m"(ctx->A[2].u32));
    __asm__ volatile("ldp w%0, w%1, %2"::"i"(REG_A4),"i"(REG_A5),"m"(ctx->A[4].u32));
    __asm__ volatile("ldp w%0, w%1, %2"::"i"(REG_A6),"i"(REG_A7),"m"(ctx->A[6].u32));

    __asm__ volatile("ldr w%0, %1"::"i"(REG_PC),"m"(ctx->PC));

    __asm__ volatile("ldr d%0, %1"::"i"(REG_FP0),"m"(ctx->FP[0]));
    __asm__ volatile("ldr d%0, %1"::"i"(REG_FP1),"m"(ctx->FP[1]));
    __asm__ volatile("ldr d%0, %1"::"i"(REG_FP2),"m"(ctx->FP[2]));
    __asm__ volatile("ldr d%0, %1"::"i"(REG_FP3),"m"(ctx->FP[3]));
    __asm__ volatile("ldr d%0, %1"::"i"(REG_FP4),"m"(ctx->FP[4]));
    __asm__ volatile("ldr d%0, %1"::"i"(REG_FP5),"m"(ctx->FP[5]));
    __asm__ volatile("ldr d%0, %1"::"i"(REG_FP6),"m"(ctx->FP[6]));
    __asm__ volatile("ldr d%0, %1"::"i"(REG_FP7),"m"(ctx->FP[7]));

    __asm__ volatile("ldrh w1, %0; rbit w2, w1; bfxil w1, w2, 30, 2; mov "REG_SR_ASM", w1"::"m"(ctx->SR):"x1","x2");
    if (ctx->SR & SR_S)
    {
        if (ctx->SR & SR_M)
            __asm__ volatile("mov w%0, "REG_MSP_ASM::"i"(REG_A7));
        else
            __asm__ volatile("mov w%0, "REG_ISP_ASM::"i"(REG_A7));
    }
    else
        __asm__ volatile("mov w%0, "REG_USP_ASM::"i"(REG_A7));
}

void M68K_SaveContext(struct M68KState *ctx)
{
    __asm__ volatile("mov w1, "REG_CACR_ASM"; str w1, %0"::"m"(ctx->CACR):"x1");
    __asm__ volatile("mov x1, "CTX_INSN_COUNT_ASM"; str x1, %0"::"m"(ctx->INSN_COUNT):"x1");
    
    __asm__ volatile("mov w1, "REG_FPSR_ASM"; str w1, %0"::"m"(ctx->FPSR):"x1");
    __asm__ volatile("mov w1, "REG_FPIAR_ASM"; str w1, %0"::"m"(ctx->FPIAR):"x1");
    __asm__ volatile("umov w1, "REG_FPCR_ASM"; strh w1, %0"::"m"(ctx->FPCR):"x1");
    
    __asm__ volatile("stp w%0, w%1, %2"::"i"(REG_D0),"i"(REG_D1),"m"(ctx->D[0].u32));
    __asm__ volatile("stp w%0, w%1, %2"::"i"(REG_D2),"i"(REG_D3),"m"(ctx->D[2].u32));
    __asm__ volatile("stp w%0, w%1, %2"::"i"(REG_D4),"i"(REG_D5),"m"(ctx->D[4].u32));
    __asm__ volatile("stp w%0, w%1, %2"::"i"(REG_D6),"i"(REG_D7),"m"(ctx->D[6].u32));

    __asm__ volatile("stp w%0, w%1, %2"::"i"(REG_A0),"i"(REG_A1),"m"(ctx->A[0].u32));
    __asm__ volatile("stp w%0, w%1, %2"::"i"(REG_A2),"i"(REG_A3),"m"(ctx->A[2].u32));
    __asm__ volatile("stp w%0, w%1, %2"::"i"(REG_A4),"i"(REG_A5),"m"(ctx->A[4].u32));
    __asm__ volatile("stp w%0, w%1, %2"::"i"(REG_A6),"i"(REG_A7),"m"(ctx->A[6].u32));

    __asm__ volatile("str w%0, %1"::"i"(REG_PC),"m"(ctx->PC));

    __asm__ volatile("str d%0, %1"::"i"(REG_FP0),"m"(ctx->FP[0]));
    __asm__ volatile("str d%0, %1"::"i"(REG_FP1),"m"(ctx->FP[1]));
    __asm__ volatile("str d%0, %1"::"i"(REG_FP2),"m"(ctx->FP[2]));
    __asm__ volatile("str d%0, %1"::"i"(REG_FP3),"m"(ctx->FP[3]));
    __asm__ volatile("str d%0, %1"::"i"(REG_FP4),"m"(ctx->FP[4]));
    __asm__ volatile("str d%0, %1"::"i"(REG_FP5),"m"(ctx->FP[5]));
    __asm__ volatile("str d%0, %1"::"i"(REG_FP6),"m"(ctx->FP[6]));
    __asm__ volatile("str d%0, %1"::"i"(REG_FP7),"m"(ctx->FP[7]));

    __asm__ volatile("umov w1, "REG_SR_ASM"; rbit w2, w1; bfxil w1, w2, 30, 2; strh w1, %0"::"m"(ctx->SR):"x1","x2");
    if (ctx->SR & SR_S)
    {
        if (ctx->SR & SR_M)
            __asm__ volatile("mov "REG_MSP_ASM", w%0"::"i"(REG_A7));
        else
            __asm__ volatile("mov "REG_ISP_ASM", w%0"::"i"(REG_A7));
    }
    else
        __asm__ volatile("mov "REG_USP_ASM", w%0"::"i"(REG_A7));
    
    __asm__ volatile("mov w1, "REG_USP_ASM"; str w1, %0"::"m"(ctx->USP):"x1");
    __asm__ volatile("mov w1, "REG_MSP_ASM"; str w1, %0"::"m"(ctx->MSP):"x1");
    __asm__ volatile("mov w1, "REG_ISP_ASM"; str w1, %0"::"m"(ctx->ISP):"x1");
}

void M68K_PrintContext(struct M68KState *m68k)
{
    kprintf("[JIT] M68K Context:\n[JIT] ");

    for (int i=0; i < 8; i++) {
        if (i==4)
            kprintf("\n[JIT] ");
        kprintf("    D%d = 0x%08x", i, BE32(m68k->D[i].u32));
    }
    kprintf("\n[JIT] ");

    for (int i=0; i < 8; i++) {
        if (i==4)
            kprintf("\n[JIT] ");
        kprintf("    A%d = 0x%08x", i, BE32(m68k->A[i].u32));
    }
    kprintf("\n[JIT] ");

    kprintf("    PC = 0x%08x    SR = ", BE32((int)m68k->PC));
    uint16_t sr = BE16(m68k->SR);
    
    kprintf("T%d|", sr >> 14);
    
    if (sr & SR_S)
        kprintf("S");
    else
        kprintf(".");
    
    if (sr & SR_M)
        kprintf("M|");
    else
        kprintf(".|");
    
    kprintf("IPM%d|", (sr >> 8) & 7);

    if (sr & SR_X)
        kprintf("X");
    else
        kprintf(".");

    if (sr & SR_N)
        kprintf("N");
    else
        kprintf(".");

    if (sr & SR_Z)
        kprintf("Z");
    else
        kprintf(".");

    if (sr & SR_V)
        kprintf("V");
    else
        kprintf(".");

    if (sr & SR_C)
        kprintf("C");
    else
        kprintf(".");

    kprintf("\n[JIT]     CACR=0x%08x    VBR= 0x%08x", BE32(m68k->CACR), BE32(m68k->VBR));
    kprintf("\n[JIT]     USP= 0x%08x    MSP= 0x%08x    ISP= 0x%08x\n[JIT] ", BE32(m68k->USP.u32), BE32(m68k->MSP.u32), BE32(m68k->ISP.u32));

    for (int i=0; i < 8; i++) {
        union {
            double d;
            uint64_t u64;
            uint32_t u[2];
        } u;
        if ((i != 0) && ((i & 1) == 0))
            kprintf("\n[JIT] ");
        u.u64 = m68k->FP[i].u64;
        kprintf("    FP%d = %08x%08x (%f)", i, u.u[0], u.u[1], u.d);
    }
    kprintf("\n[JIT] ");

    kprintf("    FPSR=0x%08x    FPIAR=0x%08x   FPCR=0x%04x\n", BE32(m68k->FPSR), BE32(m68k->FPIAR), BE32(m68k->FPCR));
}
/*
uint16_t *framebuffer __attribute__((weak)) = NULL;
uint32_t pitch  __attribute__((weak))= 0;
uint32_t fb_width  __attribute__((weak))= 0;
uint32_t fb_height  __attribute__((weak))= 0;
*/
extern uint16_t *framebuffer;
extern uint32_t pitch;
extern uint32_t fb_width;
extern uint32_t fb_height;

void ExecutionLoop(struct M68KState *ctx);

void  __attribute__((used)) stub_FindUnit()
{
    __asm__ volatile(
"       .align  8                           \n"
"FindUnit:                                  \n"
"       adrp    x4, ICache                  \n"
"       add     x4, x4, :lo12:ICache        \n"
"       and     x0, x%[reg_pc], 0x1fffe0    \n" // Hash is (address >> 5) & 0xffff !!!!
"       ldr     x0, [x4, x0]                \n"
"       b       1f                          \n"
"3:                                         \n" // 2 -> 5
"       cmp     w5, w%[reg_pc]              \n"
"       b.eq    2f                          \n"
"       mov     x0, x4                      \n"
"1:     ldr     x4, [x0]                    \n"
"       ldr     x5, [x0, #32]               \n"
"       cbnz    x4, 3b                      \n"
"       mov     x0, #0                      \n"
"4:     ret                                 \n"
"2:     ldp     x6, x4, [x0, #16]           \n"
"       ldr     x5, [x4, #8]                \n"
"       cbz     x5, 4b                      \n"
"       stp     x4, x5, [x0, #16]           \n"
"       add     x7, x0, #0x10               \n" // 4 -> 7
"       str     x7, [x5]                    \n"
"       stp     x6, x7, [x4]                \n"
"       str     x4, [x6, #8]                \n"
"       ret                                 \n"

::[reg_pc]"i"(REG_PC));
}

#ifdef PISTORM_ANY_MODEL
extern volatile unsigned char bus_lock;
#endif

struct M68KState *__m68k_state;
void MainLoop();

void M68K_StartEmu(void *addr, void *fdt)
{
    //void (*arm_code)();
    struct M68KTranslationUnit * unit = (void*)0;
    struct M68KState __m68k;
    uint64_t t1=0, t2=0;
    uint32_t m68k_pc;
    uint64_t cnt1 = 0, cnt2 = 0;

    cache_setup();

    M68K_InitializeCache();

    bzero(&__m68k, sizeof(__m68k));
    //bzero((void *)4, 1020);

    __m68k_state = &__m68k;

    //*(uint32_t*)4 = 0;

    for (int fp=0; fp < 8; fp++) {
        __m68k.FP[fp].u64 = 0x7fffffffffffffffULL;
    }

#ifdef PISTORM_ANY_MODEL
    (void)fdt;
    
    __asm__ volatile("mov %0, #0":"=r"(addr));

    __m68k.ISP.u32 = BE32(*((uint32_t*)addr));
    __m68k.PC = BE32(*((uint32_t*)addr+1));
    __m68k.SR = BE16(SR_S | SR_IPL);
    __m68k.FPCR = 0;
    __m68k.JIT_CACHE_TOTAL = tlsf_get_total_size(jit_tlsf);
    __m68k.JIT_CACHE_FREE = tlsf_get_free_size(jit_tlsf);
    __m68k.JIT_UNIT_COUNT = 0;
    __m68k.JIT_SOFTFLUSH_THRESH = EMU68_WEAK_CFLUSH_LIMIT;
    __m68k.JIT_CONTROL = EMU68_WEAK_CFLUSH ? JCCF_SOFT : 0;
    __m68k.JIT_CONTROL |= (emu68_icnt & JCCB_INSN_DEPTH_MASK) << JCCB_INSN_DEPTH;
    __m68k.JIT_CONTROL |= (emu68_irng & JCCB_INLINE_RANGE_MASK) << JCCB_INLINE_RANGE;
    __m68k.JIT_CONTROL |= (EMU68_MAX_LOOP_COUNT & JCCB_LOOP_COUNT_MASK) << JCCB_LOOP_COUNT;
    __m68k.JIT_CONTROL2 = chip_slowdown ? JC2F_CHIP_SLOWDOWN : 0;
    __m68k.JIT_CONTROL2 |= dbf_slowdown ? JC2F_DBF_SLOWDOWN : 0;
    __m68k.JIT_CONTROL2 |= (emu68_ccrd  << JC2B_CCR_SCAN_DEPTH); 
    __m68k.JIT_CONTROL2 |= ((cs_dist - 1) << JC2B_CHIP_SLOWDOWN_RATIO);
    __m68k.JIT_CONTROL2 |= blitwait ? JC2F_BLITWAIT : 0;
#else
    __m68k.D[0].u32 = BE32((uint32_t)pitch);
    __m68k.D[1].u32 = BE32((uint32_t)fb_width);
    __m68k.D[2].u32 = BE32((uint32_t)fb_height);
    __m68k.A[0].u32 = BE32((uint32_t)(intptr_t)framebuffer);

    __m68k.A[6].u32 = BE32((intptr_t)fdt);
    __m68k.ISP.u32 = BE32(((intptr_t)addr - 4096)& 0xfffff000);
    __m68k.PC = BE32((intptr_t)addr);
    __m68k.ISP.u32 = BE32(BE32(__m68k.ISP.u32) - 4);
    __m68k.SR = BE16(SR_S | SR_IPL);
    __m68k.FPCR = 0;
    __m68k.JIT_CACHE_TOTAL = tlsf_get_total_size(jit_tlsf);
    __m68k.JIT_CACHE_FREE = tlsf_get_free_size(jit_tlsf);
    __m68k.JIT_UNIT_COUNT = 0;
    __m68k.JIT_SOFTFLUSH_THRESH = EMU68_WEAK_CFLUSH_LIMIT;
    __m68k.JIT_CONTROL = EMU68_WEAK_CFLUSH ? JCCF_SOFT : 0;
    __m68k.JIT_CONTROL |= (emu68_icnt & JCCB_INSN_DEPTH_MASK) << JCCB_INSN_DEPTH;
    __m68k.JIT_CONTROL |= (emu68_irng & JCCB_INLINE_RANGE_MASK) << JCCB_INLINE_RANGE;
    __m68k.JIT_CONTROL |= (EMU68_MAX_LOOP_COUNT & JCCB_LOOP_COUNT_MASK) << JCCB_LOOP_COUNT;
    __m68k.JIT_CONTROL2 = (emu68_ccrd << JC2B_CCR_SCAN_DEPTH);
    *(uint32_t *)(intptr_t)(BE32(__m68k.ISP.u32)) = 0;
#endif
    of_node_t *node = dt_find_node("/chosen");
    if (node)
    {
        of_property_t * prop = dt_find_property(node, "bootargs");
        if (prop)
        {
            if (strstr(prop->op_value, "enable_cache"))
                __m68k.CACR = BE32(0x80008000);

#ifdef PISTORM_ANY_MODEL
            if (strstr(prop->op_value, "enable_c0_slow"))
                mmu_map(0xC00000, 0xC00000, 524288, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_ATTR_CACHED, 0);
            if (strstr(prop->op_value, "enable_c8_slow"))
                mmu_map(0xC80000, 0xC80000, 524288, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_ATTR_CACHED, 0);
            if (strstr(prop->op_value, "enable_d0_slow"))
                mmu_map(0xd00000, 0xd00000, 524288, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_ATTR_CACHED, 0);

            extern uint32_t swap_df0_with_dfx;
            extern uint32_t move_slow_to_chip;

            if (strstr(prop->op_value, "swap_df0_with_df1"))
                swap_df0_with_dfx = 1;
            if (strstr(prop->op_value, "swap_df0_with_df2"))
                swap_df0_with_dfx = 2;
            if (strstr(prop->op_value, "swap_df0_with_df3"))
                swap_df0_with_dfx = 3;

            if (strstr(prop->op_value, "move_slow_to_chip"))
                move_slow_to_chip = 1;
#endif
        }       
    }

    kprintf("[JIT]\n");
    M68K_PrintContext(&__m68k);

    kprintf("[JIT] Let it go...\n");

    clear_entire_dcache();

__asm__ volatile(
"       dsb     ish                 \n"
"       tlbi    VMALLE1IS           \n" /* Flush tlb */
"       dsb     sy                  \n"
"       isb                         \n");

#ifdef PISTORM_ANY_MODEL
    extern volatile int housekeeper_enabled;
    housekeeper_enabled = 1;
#endif

    __asm__ volatile("mrs %0, CNTPCT_EL0":"=r"(t1));
    __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt1));
    __asm__ volatile("mov %0, x%1":"=r"(m68k_pc):"i"(REG_PC));
    __asm__ volatile("mov "CTX_LAST_PC_ASM", %w0"::"r"(0xffffffff));

    //arm_code = NULL;
    //*(void**)(&arm_code) = NULL;

    (void)unit;

    /* Save the context to CTX_POINTER_ASM, it will be fetched in main loop */
    __asm__ volatile("mov "CTX_POINTER_ASM", %0"::"r"(&__m68k));

    /* Fire PPC */
    extern spinlock_t PPCStart;
    spinlock_release(&PPCStart);

    /* Start M68k now */
#ifndef PISTORM_ANY_MODEL
    __asm__ volatile("bl MainLoop" ::: "x0", "x1", "x2", "x3",
                                   "x4", "x5", "x6", "x7",
                                   "x8", "x9", "x10", "x11",
                                   "x12", "x13", "x14", "x15",
                                   "x16", "x17", "x18", "x19",
                                   "x20", "x21", "x22", "x23",
                                   "x24", "x25", "x26", "x27",
                                   "x28", "x29", "x30");
#else
    MainLoop();
#endif

    __asm__ volatile("mrs %0, CNTPCT_EL0":"=r"(t2));
    uint64_t frq;
    __asm__ volatile("mrs %0, CNTFRQ_EL0":"=r"(frq));
    __asm__ volatile("mrs %0, PMCCNTR_EL0":"=r"(cnt2));
    frq = frq & 0xffffffff;
    kprintf("[JIT] Time spent in m68k mode: %lld us\n", 1000000 * (t2-t1) / frq);

    kprintf("[JIT] Back from translated code.\n");

    kprintf("[JIT]\n");
    M68K_PrintContext(&__m68k);

    M68K_DumpStats();

    kprintf("[JIT] Number of m68k instructions executed (rough): %lld\n", __m68k.INSN_COUNT);
    kprintf("[JIT] Number of ARM cpu cycles consumed: %lld\n", cnt2 - cnt1);

    if (debug_cnt & 1)
    {
        uint64_t tmp;
        __asm__ volatile("mrs %0, PMEVCNTR0_EL0":"=r"(tmp));
        kprintf("[JIT] Number of m68k instructions executed: %lld\n", tmp);
    }
    if (debug_cnt & 2)
    {
        uint64_t tmp;
        __asm__ volatile("mrs %0, PMEVCNTR2_EL0":"=r"(tmp));
        kprintf("[JIT] Number of m68k JIT blocks executed: %lld\n", tmp);
    }
        //kprintf("[BOOT] reg 0xf3000034 = %08x\n", LE32(*(volatile uint32_t *)0xf3000034));
}
