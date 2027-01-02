/*
    Copyright © 2020 Michal Schulz <michal.schulz@gmx.de>
    https://github.com/michalsc

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include "globals.h"
#include <stdint.h>
#include <emu68/aarch64/mmu.h>
#include "support.h"
#include "tlsf.h"
#include "A64.h"
#include "devicetree.h"

#define DV2P(x) /* x */
#define DMAP(x) /* x */

/* Virtual base of physical address space at 0x0 (320GB) */
static const uintptr_t PHYS_VIRT_OFFSET = 0xffffff9000000000;

struct mmu_page
{
    union
    {
        struct mmu_page *mp_next;
        uint64_t mp_entries[512];
    };
};

/* L1 table for bottom half. Filled from startup code */
__attribute__((used, section(".mmu"))) struct mmu_page mmu_user_L1;

/* L1 table for top half */
__attribute__((used, section(".mmu"))) struct mmu_page mmu_kernel_L1;
/* One additional directory to map the 1GB kernel address space in 2MB pages here */
__attribute__((used, section(".mmu"))) struct mmu_page mmu_kernel_L2;

static struct mmu_page *mmu_free_pages;

static void *get_4k_page()
{
    struct mmu_page *p = NULL;

    /* Check if there is a free 4k page */
    if (!mmu_free_pages)
    {
        kprintf("Out of 4K pages for MMU tables!\n");
        while(1);
        #if 0
        if (serial_up)
            kprintf("No more 4K pages to use? Grab topmost 2MB of RAM\n");

        of_node_t *e = dt_find_node("/memory");
        if (e)
        {
            of_property_t *p = dt_find_property(e, "reg");
            uint32_t *range = p->op_value;
            int size_cells = dt_get_property_value_u32(e, "#size-cells", 1, TRUE);
            int address_cells = dt_get_property_value_u32(e, "#address-cells", 1, TRUE);
            int block_size = 4 * (size_cells + address_cells);
            int block_count = p->op_length / block_size;
            int block_top = 0;

            uintptr_t top_of_ram = 0;

            for (int block = 0; block < block_count; block++)
            {
                if (sys_memory[block].mb_Base + sys_memory[block].mb_Size > top_of_ram)
                {
                    block_top = block;
                    top_of_ram = sys_memory[block].mb_Base + sys_memory[block].mb_Size;
                }
            }

            /* Decrease the size of memory block by 2MB */
            sys_memory[block_top].mb_Size -= (1 << 21);
            uintptr_t mmu_ploc = sys_memory[block_top].mb_Base + sys_memory[block_top].mb_Size;
            
            /* Update reg property */
            for (int block=0; block < block_count; block++)
            {
                uintptr_t size = sys_memory[block].mb_Size;

                for (int i=0; i < size_cells; i++)
                {
                    range[address_cells + size_cells - 1 - i] = BE32(size);
                    size >>= 32;
                }

                range += block_size / 4;
            }

            /*
                Perform add of the range address with 0xffffff9000000000, that way it will
                be 1:1 mapped to VA in an uncached region
            */
            mmu_ploc += PHYS_VIRT_OFFSET;

            /* Chain the new 512 4K pages in our page pool */
            mmu_free_pages = (void *)mmu_ploc;
            mmu_free_pages->mp_next = NULL;

            for (int i=0; i < 511; i++)
            {
                struct mmu_page *last = mmu_free_pages;
                mmu_free_pages = mmu_free_pages + 1;
                mmu_free_pages->mp_next = last;
            }
        }
        #endif
    }

    /* Now try to grab new 4K page */
    if (mmu_free_pages)
    {
        /* Get pointer to next free 4k page */
        p = mmu_free_pages;

        /* Update pointer to free pages */
        mmu_free_pages = p->mp_next;
    }
    else 
    {
        kprintf("Failed to get 4K page!\n");
        while(1);
    }
    return p;
}

static void free_4k_page(void *page)
{
    struct mmu_page *p = page;

    /* Put the 4K page back to the pool */
    p->mp_next = mmu_free_pages;
    mmu_free_pages = p;
}

uintptr_t mmu_virt2phys(uintptr_t addr)
{
    uintptr_t phys = 0;
    uint64_t *tbl = NULL;
    int idx_l1, idx_l2, idx_l3;
    uint64_t tmp;

    DV2P(kprintf("virt2phys(%p)\n", addr));

    if (addr & 0xffff000000000000) {
        DV2P(kprintf("selecting kernel tables\n"));
        __asm__ volatile("mrs %0, TTBR1_EL1":"=r"(tbl));
        tbl = (uint64_t *)((uintptr_t)tbl + PHYS_VIRT_OFFSET);
    } else {
        DV2P(kprintf("selecting user tables\n"));
        __asm__ volatile("mrs %0, TTBR0_EL1":"=r"(tbl));
        tbl = (uint64_t *)((uintptr_t)tbl + PHYS_VIRT_OFFSET);
    }

    DV2P(kprintf("L1 table: %p\n", tbl));

    idx_l1 = (addr >> 30) & 0x1ff;
    idx_l2 = (addr >> 21) & 0x1ff;
    idx_l3 = (addr >> 12) & 0x1ff;

    DV2P(kprintf("idx_l1 = %d, idx_l2 = %d, idx_l3 = %d\n", idx_l1, idx_l2, idx_l3));

    tmp = tbl[idx_l1];
    DV2P(kprintf("item in L1 table: %016x\n", tmp));
    if (tmp & 1)
    {
        DV2P(kprintf("is valid\n"));
        if (tmp & 2) {
            tbl = (uint64_t *)((tmp & 0x0000fffffffff000) + PHYS_VIRT_OFFSET);
            DV2P(kprintf("L2 table at %p\n", tbl));

            tmp = tbl[idx_l2];
            DV2P(kprintf("item in L2 table: %016x\n", tmp));
            if (tmp & 1)
            {
                DV2P(kprintf("is valid\n"));
                if (tmp & 2)
                {
                    tbl = (uint64_t *)((tmp & 0x0000fffffffff000) + PHYS_VIRT_OFFSET);
                    DV2P(kprintf("L3 table at %p\n", tbl));

                    tmp = tbl[idx_l3];
                    DV2P(kprintf("item in L3 table: %016x\n", tmp));
                    if ((tmp & 3) == 3)
                    {
                        DV2P(kprintf("is valid 4K page\n"));
                        phys = (tmp & 0xfffffffff000) + (addr & 0xfff);
                    }
                    else {
                        DV2P(kprintf("invalid!\n"));
                        return -1;
                    }
                }
                else {
                    DV2P(kprintf("2MB page!\n"));
                    phys = (tmp & 0xffffffe00000) + (addr & 0x1fffff);
                }
            }
            else
            {
                DV2P(kprintf("invalid!\n"));
                return -1;
            }
        } else {
            DV2P(kprintf("1GB page!\n"));
            phys = (tmp & 0xffffc0000000) + (addr & 0x3fffffff);
        }
    }
    else {
        DV2P(kprintf("invalid!\n"));
        return -1;
    }

    DV2P(kprintf("returning %p\n", phys));

    return phys;
}

struct MemoryBlock *sys_memory;

extern uint32_t vid_memory;
extern uintptr_t vid_base;
extern uintptr_t unicam_base;
extern uintptr_t aga_chip_base;   /* AGA-STORM virtualni chip RAM (fizički) */
extern uint32_t aga_chip_size;
extern uintptr_t unicam_size;
#ifdef FRF_VIRTUAL_AGA
extern uintptr_t frf_z3ram_phys;
extern uint32_t frf_z3ram_size;
#include "frf_kick.h"
extern uintptr_t frf_snap_pool_phys;
extern uintptr_t frf_menu_phys;
extern uint32_t frf_menu_bytes;
extern uint32_t frf_snap_pool_slots, frf_snap_slot_bytes;
#endif

void mmu_init()
{
    /*
        At this stage the user space memory is not set up yet, but the kernel runs in high address
        space, so it is safe to adjust the MMU tables for lower region. Here, only peripherals are
        mapped, but the rest will come very soon.
    */

    uintptr_t mmu_ploc = 0;

    of_node_t *e = dt_find_node("/memory");

    if (e)
    {
        of_property_t *p = dt_find_property(e, "reg");
        uint32_t *range = p->op_value;
        int size_cells = dt_get_property_value_u32(e, "#size-cells", 1, TRUE);
        int address_cells = dt_get_property_value_u32(e, "#address-cells", 1, TRUE);
        int block_size = 4 * (size_cells + address_cells);
        int block_count = p->op_length / block_size;

        int cma_set = 0;

        sys_memory = tlsf_malloc(tlsf, (1 + block_count) * sizeof(struct MemoryBlock));
        for (int block=0; block < block_count; block++)
        {
            int last_block = (block == block_count - 1);
            uintptr_t addr = 0;
            uintptr_t size = 0;
            int update_needed = 0;

            for (int i=0; i < address_cells; i++)
            {
                addr = (addr << 32) | BE32(range[i]);
            }
            for (int i=0; i < size_cells; i++)
            {
                size = (size << 32) | BE32(range[i + address_cells]);
            }

            /* 
                If this is the last block, borrow 2MB from there for initial MMU page pool, then take 
                memory from there for m68k and PPC jit, too.
            */
            if (last_block) {
                of_node_t *e = dt_find_node("/emu68");

                size -= 2*1024*1024;
                update_needed = 1;
                mmu_ploc = addr + size;

                uint32_t m68k_jit_size = dt_get_property_value_u32(e, "m68k-jit-size", 0, FALSE) << 20;
                size -= m68k_jit_size;
                globals.m68k_jit_phys_base = (void *)(addr + size);

                if (dt_find_property(e, "ppc-enable"))
                {
                    uint32_t ppc_jit_size = dt_get_property_value_u32(e, "ppc-jit-size", 0, FALSE) << 20;
                    size -= ppc_jit_size;
                    globals.ppc_jit_phys_base = (void *)(addr + size);
                }
            }

            if (vid_memory != 0 && vid_base == 0) {
                if (addr + size <= 0x40000000) {
                    size -= (vid_memory + 2) << 20;
                    vid_base = addr + size + (2 << 20);
                    update_needed = 1;
                }
            }

            if (unicam_size != 0 && unicam_base == 0) {
                if (addr + size <= 0x40000000) {
                    size -= (unicam_size + 0x1fffff) & ~0x1fffff;
                    size -= 2 << 20;
                    unicam_base = addr + size + (2 << 20);
                    update_needed = 1;
                }
            }

            /* AGA-STORM: rezerviraj virtualni chip RAM (poravnat na 2 MB) */
            if (aga_chip_size != 0 && aga_chip_base == 0) {
                if (addr + size <= 0x40000000) {
                    size -= (aga_chip_size + (4 << 20) + 0x1fffff) & ~0x1fffff;
                    size -= 2 << 20;
                    aga_chip_base = addr + size + (2 << 20);
                    update_needed = 1;
                }
            }

#ifdef FRF_VIRTUAL_AGA
            /* Dedicated backing for genuine Z3 Fast RAM. Carve it out here so
               devicetree.resource cannot register these same bytes as generic
               Emu68 /memory too. */
            if (last_block && frf_z3ram_size && frf_z3ram_phys == 0) {
                uintptr_t need = (frf_z3ram_size + 0x1fffff) & ~0x1fffff;
                if (size > need + (32u << 20)) {
                    size -= need;
                    frf_z3ram_phys = addr + size;
                    update_needed = 1;
                    kprintf("[BOOT] FRF Z3 Fast RAM backing: %p-%p (%u MiB)\n",
                            frf_z3ram_phys,
                            frf_z3ram_phys + frf_z3ram_size - 1,
                            frf_z3ram_size >> 20);
                } else {
                    kprintf("[BOOT] FRF Z3 Fast RAM disabled: insufficient host RAM\n");
                    frf_z3ram_size = 0;
                }
            }
            /* The settings menu's two pictures. The HVS reaches the first
               gigabyte only. */
            if (frf_menu_phys == 0 && size > (64u << 20) && addr + size <= 0x40000000) {   /* a Pi 4 has more blocks: the lowest */
                frf_menu_bytes = 12u << 20;                /* two windows of 1280 x 1040, on a 1920 x 1080 display */
                size -= frf_menu_bytes + (2u << 20);       /* and the mouse pointer's */
                frf_menu_phys = addr + size;
                update_needed = 1;
            }
#ifdef FRF_SNAP_DEV_CAPTURE
            /* Several Kickstarts to choose from (frf_kick.c). */
            if (last_block && frf_kick_phys == 0 && size > (256u << 20)) {
                size -= FRF_KICK_ROOM;
                frf_kick_phys = addr + size;
                update_needed = 1;
            }
            /* Four save state slots. The 68k keeps at least 192 MB here beside
               its Zorro III board; smaller slots before fewer of them. */
            if (last_block && frf_snap_pool_phys == 0) {
                for (uint32_t mb = 24; mb >= 8; mb -= 8) {
                    uintptr_t need = (uintptr_t)4 * mb << 20;
                    if (size < need + (192u << 20)) continue;
                    size -= need;
                    frf_snap_pool_phys = addr + size;
                    frf_snap_slot_bytes = mb << 20;
                    frf_snap_pool_slots = 4;
                    update_needed = 1;
                    break;
                }
            }
#endif
#endif

#ifdef PISTORM_ANY_MODEL
            // Adjust base and size of the memory block
            if (addr < 0x01000000) {
                size -= 0x01000000 - addr;
                addr = 0x01000000;

                update_needed = 1;
            }
#endif

            /*
                Ako /emu68/cma@0 čvor postoji (dtoverlay=cma), provjeri njegovo reg svojstvo. Ako je base address
                postavljen na 0, dodijeli mu sada nešto memorije, pod uvjetom da memorijski blok završava ispod 1GB
                (neki Pi periferni uređaji mogli bi ga trebati). Upstream c5dd251 + f5a2c00, ovdje zauzet nakon
                ostalih blokova, da njihove adrese ostanu kakve su bile.
            */
            if (!cma_set) {
                of_property_t *p = dt_find_property(dt_find_node("/emu68/cma@0"), "reg");
                if (p) {
                    uint32_t *reg = p->op_value;
                    if (reg[1] != 0 && reg[0] == 0 && addr + size <= 0x40000000) {
                        size -= (reg[1] + 0x1fffff) & ~0x1fffff;
                        size -= 2 << 20;
                        reg[0] = addr + size + (2 << 20);
                        update_needed = 1;
                        cma_set = 1;
                    }
                }
            }

            if (update_needed)
            {
                // Put the block back into device tree, this time in updated form
                uint32_t *storage = &range[address_cells];
                uintptr_t tmp = addr;
                for (int i=0; i < address_cells; i++)
                {
                    *--storage = (uint32_t)tmp;
                    tmp >>= 32;
                }

                storage = &range[address_cells + size_cells];
                tmp = size;
                for (int i=0; i < size_cells; i++)
                {
                    *--storage = (uint32_t)tmp;
                    tmp >>= 32;
                }

            }

            sys_memory[block].mb_Base = addr;
            sys_memory[block].mb_Size = size;
            
            range += block_size / 4;
        }

        sys_memory[block_count].mb_Base = 0;
        sys_memory[block_count].mb_Size = 0;
    }

    mmu_user_L1.mp_entries[0] = 0;
    mmu_user_L1.mp_entries[1] = 0;
    mmu_user_L1.mp_entries[2] = 0;
    mmu_user_L1.mp_entries[3] = 0;

    /* Initialize the MMU page pool */
    mmu_ploc += PHYS_VIRT_OFFSET;
    for (int i=0; i < 512; i++)
    {
        struct mmu_page *p = (struct mmu_page *)(mmu_ploc + i * sizeof(struct mmu_page));
        p->mp_next = mmu_free_pages;
        mmu_free_pages = p;
    }

    arm_flush_cache((intptr_t)&mmu_user_L1, sizeof(mmu_user_L1));
    arm_flush_cache((intptr_t)&mmu_kernel_L1, sizeof(mmu_kernel_L1));
    arm_flush_cache((intptr_t)&mmu_kernel_L2, sizeof(mmu_kernel_L2));

    __asm__ volatile(
"       dsb     ish                 \n"
"       tlbi    VMALLE1IS           \n" /* Flush tlb */
"       dsb     sy                  \n"
"       isb                         \n");
}

void mirror_page(uintptr_t virt)
{
    int idx_l1 = (virt >> 30) & 0x1ff;

    /* For 0..4GB create a shadow in the 4..8GB and -4..0GB areas */
    if (0 == (virt  & 0xffff000000000000))
    {
        if (idx_l1 < 4) {
            struct mmu_page *tbl_kernel;
            struct mmu_page *tbl;

            /* Update user space area */
            __asm__ volatile("mrs %0, TTBR0_EL1":"=r"(tbl));
            tbl = (struct mmu_page *)((uintptr_t)tbl + PHYS_VIRT_OFFSET);
            tbl->mp_entries[idx_l1 + 4] = tbl->mp_entries[idx_l1];
            
            /* Now fetch kernel table and update the topmost region, too */
            __asm__ volatile("mrs %0, TTBR1_EL1":"=r"(tbl_kernel));
            tbl_kernel = (struct mmu_page *)((uintptr_t)tbl_kernel + PHYS_VIRT_OFFSET);
            tbl_kernel->mp_entries[508 + idx_l1] = tbl->mp_entries[idx_l1];
        }
    }
}

void put_2m_page(uintptr_t phys, uintptr_t virt, uint32_t attr_low, uint32_t attr_high)
{
    struct mmu_page *tbl;
    int idx_l2, idx_l1;

    if (virt & 0xffff000000000000) {
        __asm__ volatile("mrs %0, TTBR1_EL1":"=r"(tbl));
        tbl = (struct mmu_page *)((uintptr_t)tbl + PHYS_VIRT_OFFSET);
    } else {
        __asm__ volatile("mrs %0, TTBR0_EL1":"=r"(tbl));
        tbl = (struct mmu_page *)((uintptr_t)tbl + PHYS_VIRT_OFFSET);
    }

    DMAP(kprintf("put_2m_page(%p, %p, %03x, %03x)\n", phys, virt, attr_low, attr_high));

    idx_l1 = (virt >> 30) & 0x1ff;
    idx_l2 = (virt >> 21) & 0x1ff;

    uint64_t tbl_2 = tbl->mp_entries[idx_l1];
    struct mmu_page *p = NULL;

    if ((tbl_2 & 3) == 0)
    {
        DMAP(kprintf("L1 is empty. Creating L2 directory\n"));

        p = get_4k_page();

        for (int i=0; i < 512; i++)
            p->mp_entries[i] = 0;

        tbl->mp_entries[idx_l1] = 3 | ((uintptr_t)p - PHYS_VIRT_OFFSET);

        /* Mirror the l2 if necessary */
        mirror_page(virt);
    }
    else if ((tbl_2 & 3) == 1)
    {
        DMAP(kprintf("L1 is a 1GB page. Changing to L2 directory\n"));

        p = get_4k_page();

        for (int i=0; i < 512; i++)
            p->mp_entries[i] = (tbl_2 & 0x7fc0000fff) + (i << 21);

        tbl->mp_entries[idx_l1] = 3 | ((uintptr_t)p - PHYS_VIRT_OFFSET);

        /* Mirror the l2 if necessary */
        mirror_page(virt);
    }
    else
    {
        DMAP(kprintf("L1 is a link to L2 directory. All ok\n"));

        p = (struct mmu_page *)((tbl_2 & 0x7ffffff000) + PHYS_VIRT_OFFSET);
    }

    if ((p->mp_entries[idx_l2] & 3) == 3)
    {
        struct mmu_page *l3 = (struct mmu_page *)((p->mp_entries[idx_l2] & 0x7ffffff000ULL) + PHYS_VIRT_OFFSET);
        DMAP(kprintf("L2 entry was pointing to L3 directory. Freeing it now \n"));
        free_4k_page(l3);
    }

    p->mp_entries[idx_l2] = phys & 0x0000ffffffe00000;
    p->mp_entries[idx_l2] |= attr_low | A64_MMU_BLOCK;
    p->mp_entries[idx_l2] |= ((uint64_t)attr_high) << 52;

    DMAP(kprintf("L2[%d] = %016x\n", idx_l2, p->mp_entries[idx_l2]));
}

void put_4k_page(uintptr_t phys, uintptr_t virt, uint32_t attr_low, uint32_t attr_high)
{
    struct mmu_page *tbl;
    int idx_l3, idx_l2, idx_l1;

    if (virt & 0xffff000000000000) {
        __asm__ volatile("mrs %0, TTBR1_EL1":"=r"(tbl));
        tbl = (struct mmu_page *)((uintptr_t)tbl + PHYS_VIRT_OFFSET);
    } else {
        __asm__ volatile("mrs %0, TTBR0_EL1":"=r"(tbl));
        tbl = (struct mmu_page *)((uintptr_t)tbl + PHYS_VIRT_OFFSET);
    }

    DMAP(kprintf("put_4k_page(%p, %p, %03x, %03x)\n", phys, virt, attr_low, attr_high));

    idx_l1 = (virt >> 30) & 0x1ff;
    idx_l2 = (virt >> 21) & 0x1ff;
    idx_l3 = (virt >> 12) & 0x1ff;

    uint64_t tbl_2 = tbl->mp_entries[idx_l1];
    struct mmu_page *p = NULL;

    if ((tbl_2 & 3) == 0)
    {
        DMAP(kprintf("L1 is empty. Creating L2 directory\n"));

        p = get_4k_page();

        for (int i=0; i < 512; i++)
            p->mp_entries[i] = 0;

        tbl->mp_entries[idx_l1] = 3 | ((uintptr_t)p - PHYS_VIRT_OFFSET);

        /* Mirror the l2 if necessary */
        mirror_page(virt);
    }
    else if ((tbl_2 & 3) == 1)
    {
        DMAP(kprintf("L1 is a 1GB page. Changing to L2 directory\n"));

        p = get_4k_page();

        for (int i=0; i < 512; i++)
            p->mp_entries[i] = (tbl_2 & 0x7fc0000fff) + (i << 21);

        tbl->mp_entries[idx_l1] = 3 | ((uintptr_t)p - PHYS_VIRT_OFFSET);

        /* Mirror the l2 if necessary */
        mirror_page(virt);
    }
    else
    {
        DMAP(kprintf("L1 is a link to L2 directory. All ok\n"));

        p = (struct mmu_page *)((tbl_2 & 0x7ffffff000) + PHYS_VIRT_OFFSET);
    }

    tbl = p;

    DMAP(kprintf("L2[%d] = %016x\n", idx_l2, p->mp_entries[idx_l2]));
    uint64_t tbl_3 = tbl->mp_entries[idx_l2];

    if ((tbl_3 & 3) == 0)
    {
        DMAP(kprintf("L2 is empty. Creating L3 directory\n"));

        p = get_4k_page();

        for (int i=0; i < 512; i++)
            p->mp_entries[i] = 0;

        tbl->mp_entries[idx_l2] = 3 | ((uintptr_t)p - PHYS_VIRT_OFFSET);
    }
    else if ((tbl_3 & 3) == 1)
    {
        DMAP(kprintf("L2 is a 2MB page. Changing to L3 directory\n"));

        p = get_4k_page();

        for (int i=0; i < 512; i++)
            p->mp_entries[i] = 3 | ((tbl_3 & 0x7fffe00fff) + (i << 12));

        tbl->mp_entries[idx_l2] = 3 | ((uintptr_t)p - PHYS_VIRT_OFFSET);
    }
    else
    {
        DMAP(kprintf("L2 is a link to L3 directory. All ok\n"));

        p = (struct mmu_page *)((tbl_3 & 0x7ffffff000) + PHYS_VIRT_OFFSET);
    }

    p->mp_entries[idx_l3] = phys & 0x0000fffffffff000;
    p->mp_entries[idx_l3] |= attr_low | 3; //MMU_PAGE;
    p->mp_entries[idx_l3] |= ((uint64_t)attr_high) << 48;

    DMAP(kprintf("L3[%d] = %016x\n", idx_l3, p->mp_entries[idx_l3]));
}

void mmu_map(uintptr_t phys, uintptr_t virt, uintptr_t length, uint32_t attr_low, uint32_t attr_high)
{
    DMAP(kprintf("mmu_map(%p, %p, %x, %04x00000000%04x)\n", phys, virt, length, attr_high, attr_low));

    /* Align virt up to 2M boundary with 4K pages */
    while ((virt & 0x1fffff) && (length >= 4096))
    {
        put_4k_page(phys, virt, attr_low, attr_high);
        phys += 4096;
        virt += 4096;
        length -= 4096;
    }

    /* Now check if phys is sill aligned to 2M boundary. If not, continue using 4K pages */
    if ((phys & 0x1fffff) == 0)
    {
        /* Phys was aligned. Continue pushing 2M pages */
        while (length >= 2*1024*1024)
        {
            put_2m_page(phys, virt, attr_low, attr_high);
            phys += 2*1024*1024;
            virt += 2*1024*1024;
            length -= 2*1024*1024;
        }
    }

    /* Put the rest using 4K pages */
    while (length >= 4096)
    {
        put_4k_page(phys, virt, attr_low, attr_high);
        phys += 4096;
        virt += 4096;
        length -= 4096;
    }

        __asm__ volatile(
"       dsb     ish                 \n"
"       tlbi    VMALLE1IS           \n" /* Flush tlb */
"       dsb     sy                  \n"
"       isb                         \n");
}

void mmu_unmap(uintptr_t virt, uintptr_t length)
{
    /* clear leaf entries for the range: 4K pages, or whole 2M blocks when it
       covers them. Partially covered 2M blocks get split first - page by page
       through put_4k_page. */
    DMAP(kprintf("mmu_unmap(%p, %x)\n", virt, length));
    struct mmu_page *root;
    if (virt & 0xffff000000000000) {
        __asm__ volatile("mrs %0, TTBR1_EL1":"=r"(root));
    } else {
        __asm__ volatile("mrs %0, TTBR0_EL1":"=r"(root));
    }
    root = (struct mmu_page *)((uintptr_t)root + PHYS_VIRT_OFFSET);

    while (length >= 4096)
    {
        int idx_l1 = (virt >> 30) & 0x1ff;
        int idx_l2 = (virt >> 21) & 0x1ff;
        int idx_l3 = (virt >> 12) & 0x1ff;
        uint64_t e1 = root->mp_entries[idx_l1];
        if ((e1 & 3) != 3) { virt += 4096; length -= 4096; continue; }   /* nemapirano ili 1G blok: ostavi */
        struct mmu_page *l2 = (struct mmu_page *)((e1 & 0x7ffffff000ULL) + PHYS_VIRT_OFFSET);
        uint64_t e2 = l2->mp_entries[idx_l2];
        if ((e2 & 3) == 1)
        {
            if ((virt & 0x1fffff) == 0 && length >= 0x200000) {
                l2->mp_entries[idx_l2] = 0;
                virt += 0x200000; length -= 0x200000;
                continue;
            }
            /* razdvoji blok na 4K stranice, zatim propusti i obriši jednu */
            uint32_t attr_low = (uint32_t)(e2 & 0xfff) & ~3u;
            uint32_t attr_high = (uint32_t)(e2 >> 52);
            uintptr_t base_phys = e2 & 0x0000ffffffe00000ULL;
            uintptr_t base_virt = virt & ~0x1fffffULL;
            for (int i = 0; i < 512; i++)
                put_4k_page(base_phys + ((uintptr_t)i << 12), base_virt + ((uintptr_t)i << 12), attr_low, attr_high);
            e2 = l2->mp_entries[idx_l2];
        }
        if ((e2 & 3) == 3)
        {
            struct mmu_page *l3 = (struct mmu_page *)((e2 & 0x7ffffff000ULL) + PHYS_VIRT_OFFSET);
            l3->mp_entries[idx_l3] = 0;
        }
        virt += 4096; length -= 4096;
    }

    __asm__ volatile(
"       dsb     ish                 \n"
"       tlbi    VMALLE1IS           \n"
"       dsb     sy                  \n"
"       isb                         \n");
}
void mmu_print_stats(void) { }
