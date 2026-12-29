/*
    Copyright © 2019 Michal Schulz <michal.schulz@gmx.de>
    https://github.com/michalsc

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include <stdint.h>
#include <stdarg.h>

#include "devicetree.h"
#include "support_rpi.h"
#include "mmu.h"
#include "tlsf.h"
#include "spinlock.h"

#ifdef PISTORM_ANY_MODEL
#include "ps_protocol.h"
#endif

static int serial_up = 0;

#define ARM_PERIIOBASE ((intptr_t)io_base)

#ifdef PISTORM_ANY_MODEL

uint8_t *q_buffer;
volatile uint64_t q_head;
volatile uint64_t q_tail;
spinlock_t q_lock;
#define Q_SIZE (2*1024*1024)

void q_push(uint8_t data)
{
    spinlock_acquire(&q_lock);

    while(q_tail + Q_SIZE <= q_head)
        __asm__ volatile("yield");

    q_buffer[q_head & (Q_SIZE - 1)] = data;
    __sync_add_and_fetch(&q_head, 1);

    spinlock_release(&q_lock);
}

uint8_t q_pop()
{
    while (q_tail == q_head) {
        __asm__ volatile("wfe");
    }

    uint8_t data = q_buffer[q_tail & (Q_SIZE - 1)];
    __sync_add_and_fetch(&q_tail, 1);
    return data;
}

int redirect = 0;
int fast_serial = 0;

void putByte(void *io_base, char chr)
{
    (void)io_base;

    if (chr == 0)
        return;

    if (redirect)
    {
        if (chr == '\n')
            q_push('\r');
        q_push(chr);
    }
    else
    {
        if (fast_serial) {
            if (chr == '\n')
                fastSerial_putByte('\r');
            fastSerial_putByte(chr);
        }
        else {
            if (chr == '\n')
                bitbang_putByte('\r');
            bitbang_putByte(chr);
        }
    }
}

void serial_writer()
{
    redirect = 1;

    if (fast_serial) {
        while(1) {
            fastSerial_putByte(q_pop());
        }
    }
    else {
        while(1) {
            bitbang_putByte(q_pop());
        }
    }
}

#else

static inline void waitSerOUT(void *io_base)
{
    while(1)
    {
       if ((rd32le(PL011_0_BASE + PL011_FR) & PL011_FR_TXFF) == 0) break;
    }
}

static inline void putByte(void *io_base, char chr)
{
    if (chr == 0)
        return;

    if (serial_up)
    {
        waitSerOUT(io_base);

        if (chr == '\n')
        {
            wr32le(PL011_0_BASE + PL011_DR, '\r');
            waitSerOUT(io_base);
        }
        wr32le(PL011_0_BASE + PL011_DR, (uint8_t)chr);
        waitSerOUT(io_base);
    }
}

#endif

#undef ARM_PERIIOBASE
#define ARM_PERIIOBASE 0xf2000000

volatile unsigned char print_lock = 0;

void __printf_chk(int, const char *restrict format, ...)
{
#ifdef FRF_RELEASE_QUIET                        /* the radio may own the UART, and text costs start-up time */
    (void)format;
    return;
#else
    va_list v;
    va_start(v, format);

    while (__atomic_test_and_set(&print_lock, __ATOMIC_ACQUIRE))
        __asm__ volatile("yield");

    vkprintf_pc(putByte, (void *)ARM_PERIIOBASE, format, v);

    __atomic_clear(&print_lock, __ATOMIC_RELEASE);

    va_end(v);
#endif
}


void __fprintf_chk(void *, int, const char *restrict format, ...)
{
    (void)format;

    va_list v;
    va_start(v, format);

    while (__atomic_test_and_set(&print_lock, __ATOMIC_ACQUIRE))
        __asm__ volatile("yield");

    vkprintf_pc(putByte, (void *)ARM_PERIIOBASE, format, v);

    __atomic_clear(&print_lock, __ATOMIC_RELEASE);

    va_end(v);
}

void kprintf(const char * restrict format, ...)
{
#ifdef FRF_RELEASE_QUIET                        /* the radio may own the UART, and text costs start-up time */
    (void)format;
    return;
#else
    va_list v;
    va_start(v, format);

    while(__atomic_test_and_set(&print_lock, __ATOMIC_ACQUIRE)) __asm__ volatile("yield");

    vkprintf_pc(putByte, (void*)ARM_PERIIOBASE, format, v);

    __atomic_clear(&print_lock, __ATOMIC_RELEASE);

    va_end(v);
#endif
}

void vkprintf(const char * restrict format, va_list args)
{
#ifdef FRF_RELEASE_QUIET                        /* the radio may own the UART, and text costs start-up time */
    (void)format; (void)args;
    return;
#else
    while(__atomic_test_and_set(&print_lock, __ATOMIC_ACQUIRE)) __asm__ volatile("yield");

    vkprintf_pc(putByte, (void*)ARM_PERIIOBASE, format, args);

    __atomic_clear(&print_lock, __ATOMIC_RELEASE);
#endif
}

/* status register flags */

#define MBOX_TX_FULL (1UL << 31)
#define MBOX_RX_EMPTY (1UL << 30)
#define MBOX_CHANMASK 0xF

/* VideoCore tags used. */

#define VCTAG_GET_ARM_MEMORY     0x00010005
#define VCTAG_GET_CLOCK_RATE     0x00030002

#define VCCLOCK_PIXEL            9

/*----------------------------------------------------------------------------*/

static uint32_t mbox_recv(uint32_t channel)
{
	volatile uint32_t *mbox_read = (uint32_t*)(ARM_PERIIOBASE + 0xB880);
	volatile uint32_t *mbox_status = (uint32_t*)(ARM_PERIIOBASE + 0xB898);
	uint32_t response, status;

	do
	{
		do
		{
			status = LE32(*mbox_status);
			dsb();
		}
		while (status & MBOX_RX_EMPTY);

		dmb();
		response = LE32(*mbox_read);
		dmb();
	}
	while ((response & MBOX_CHANMASK) != channel);

	return (response & ~MBOX_CHANMASK);
}

/*----------------------------------------------------------------------------*/

static void mbox_send(uint32_t channel, uint32_t data)
{
	volatile uint32_t *mbox_write = (uint32_t*)(ARM_PERIIOBASE + 0xB8A0);
	volatile uint32_t *mbox_status = (uint32_t*)(ARM_PERIIOBASE + 0xB898);
	uint32_t status;

	data &= ~MBOX_CHANMASK;
	data |= channel & MBOX_CHANMASK;

	do
	{
		status = LE32(*mbox_status);
		dsb();
	}
	while (status & MBOX_TX_FULL);

	dmb();
	*mbox_write = LE32(data);
}

//uint32_t FBReq[128] __attribute__((aligned(16)));
uint32_t *FBReq = (uint32_t *)0xffffff9000001000;

/* Report physical Pi model, not the optional fallback device-tree model.
 * Firmware property tag 0x00010002 (GET_BOARD_REVISION). Only queried during
 * single-core early boot, before the USB thread is allowed to use mailbox. */
uint32_t frf_get_board_revision(void)
{
    FBReq[0] = LE32(7u * 4u);
    FBReq[1] = 0;
    FBReq[2] = LE32(0x00010002u);
    FBReq[3] = LE32(4u);
    FBReq[4] = 0;
    FBReq[5] = 0;
    FBReq[6] = 0;
    arm_flush_cache((intptr_t)FBReq, 28);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);
    arm_dcache_invalidate((intptr_t)FBReq, 28);
    if ((LE32(FBReq[1]) & 0x80000000u) == 0 ||
        (LE32(FBReq[4]) & 0x80000000u) == 0)
        return 0;
    return LE32(FBReq[5]);
}

uint32_t get_clock_rate(uint32_t clock_id)
{
    FBReq[0] = LE32(4*8);       // Length
    FBReq[1] = 0;               // Request
    FBReq[2] = LE32(0x00030002);// GetClockRate
    FBReq[3] = LE32(8);
    FBReq[4] = 0;
    FBReq[5] = LE32(clock_id);
    FBReq[6] = 0;
    FBReq[7] = 0;

    arm_flush_cache((intptr_t)FBReq, 32);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);

    return LE32(FBReq[6]);
}

#ifdef FRF_PI4_XHCI_HID
/* Raspberry Pi firmware property tag used by the working bcmpcie.library
 * after BCM2711 PCIe reset: reload/notify the VL805 firmware at BDF 01:00.0.
 * The tag has one 32-bit input value, so its request length is 4 bytes. */
int frf_notify_xhci_reset(uint32_t pci_bdf)
{
    FBReq[0] = LE32(7u * 4u);
    FBReq[1] = 0;
    FBReq[2] = LE32(0x00030058u); /* NOTIFY_XHCI_RESET */
    FBReq[3] = LE32(4u);
    FBReq[4] = LE32(4u);          /* request payload length */
    FBReq[5] = LE32(pci_bdf);
    FBReq[6] = 0;

    arm_flush_cache((intptr_t)FBReq, 28);
#if defined(FRF_PI4_SAFE_VL805_NOTIFY)
    /* R125: the R115 shared mailbox helpers wait FOREVER when VideoCore
     * fails to respond. Use a bounded sender/receiver specifically for
     * NOTIFY_XHCI_RESET. This does not change other firmware APIs.
     * Never perform another notify automatically after a timeout:
     * the mailbox exchange may have been received but the reply lost.
     * Timer low counter wrap is safe for these short windows. */
    volatile uint32_t *status=(volatile uint32_t*)(ARM_PERIIOBASE+0xB898);
    volatile uint32_t *send=(volatile uint32_t*)(ARM_PERIIOBASE+0xB8A0);
    volatile uint32_t *recv=(volatile uint32_t*)(ARM_PERIIOBASE+0xB880);
    volatile uint32_t *clock=(volatile uint32_t*)(ARM_PERIIOBASE+0x3004);
    const uint32_t phys=(uint32_t)mmu_virt2phys((intptr_t)FBReq);
    uint32_t begin=LE32(*clock);
    while (LE32(*status)&MBOX_TX_FULL) {
        dsb();
        if ((uint32_t)(LE32(*clock)-begin)>=500000u)
            return -3; /* mailbox TX stuck; NO reset sent */
        __asm__ volatile("yield");
    }
    dmb();
    *send=LE32((phys&~MBOX_CHANMASK)|8u);
    dsb();
    begin=LE32(*clock);
    int replied=0;
    while ((uint32_t)(LE32(*clock)-begin)<5000000u) {
        if (LE32(*status)&MBOX_RX_EMPTY) {
            dsb();
            __asm__ volatile("yield");
            continue;
        }
        dmb();
        const uint32_t packet=LE32(*recv);
        dmb();
        if ((packet&MBOX_CHANMASK)==8u &&
             (packet&~MBOX_CHANMASK)==(phys&~MBOX_CHANMASK)) {
            replied=1;
            break;
        }
    }
    if(!replied)
        return -4; /* mailbox RX timed out, no automatic retry */
#else
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);
#endif
    arm_dcache_invalidate((intptr_t)FBReq, 28);

    if (LE32(FBReq[1]) != 0x80000000u)
        return -1;
    if ((LE32(FBReq[4]) & 0x80000000u) == 0)
        return -2;
    return 0;
}
#endif

/* AGA-STORM: brzina na kojoj sat stvarno radi, koju mjeri firmware.
   GET_CLOCK_RATE odgovara brzinom koju je ARM zatražio, pa sat koji je
   firmware sam postavio - HDMI state machine pod Emu68 - čita 0
   tamo dok radi (aga_hdmi.c). */
uint32_t get_clock_rate_measured(uint32_t clock_id)
{
    FBReq[0] = LE32(4*8);       // Duljina
    FBReq[1] = 0;               // Zahtjev
    FBReq[2] = LE32(0x00030047);// GetClockRateMeasured
    FBReq[3] = LE32(8);
    FBReq[4] = 0;
    FBReq[5] = LE32(clock_id);
    FBReq[6] = 0;
    FBReq[7] = 0;

    arm_flush_cache((intptr_t)FBReq, 32);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);
    arm_dcache_invalidate((intptr_t)FBReq, 32);

    return LE32(FBReq[6]);
}

/* AGA-STORM: jedan blok EDID-a ekrana od 128 bajtova kako ga je firmware pročitao
   (GET_EDID_BLOCK), za sample rateove koje ekran prihvaća (aga_hdmi.c).
   0 kad je stigao, -1 kad ga nema. */
int get_edid_block(uint32_t block, uint8_t *out)
{
    FBReq[0] = LE32(4*40);      // Duljina
    FBReq[1] = 0;               // Zahtjev
    FBReq[2] = LE32(0x00030020);// GetEDIDBlock
    FBReq[3] = LE32(136);       // broj bloka, njegov status, 128 bajtova
    FBReq[4] = 0;
    FBReq[5] = LE32(block);
    for (int i = 6; i < 40; i++) FBReq[i] = 0;

    arm_flush_cache((intptr_t)FBReq, 160);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);
    arm_dcache_invalidate((intptr_t)FBReq, 160);

    if (LE32(FBReq[1]) != 0x80000000 || LE32(FBReq[5]) != block || FBReq[6] != 0)
        return -1;
    const uint8_t *b = (const uint8_t *)&FBReq[7];   /* bajtovi kako ih je firmware zapisao */
    for (int i = 0; i < 128; i++) out[i] = b[i];
    return 0;
}

uint32_t get_max_clock_rate(uint32_t clock_id)
{
    FBReq[0] = LE32(4*8);       // Length
    FBReq[1] = 0;               // Request
    FBReq[2] = LE32(0x00030004);// GetMaxClockRate
    FBReq[3] = LE32(8);
    FBReq[4] = 0;
    FBReq[5] = LE32(clock_id);
    FBReq[6] = 0;
    FBReq[7] = 0;

    arm_flush_cache((intptr_t)FBReq, 32);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);

    return LE32(FBReq[6]);
}

uint32_t get_min_clock_rate(uint32_t clock_id)
{
    FBReq[0] = LE32(4*8);       // Length
    FBReq[1] = 0;               // Request
    FBReq[2] = LE32(0x00030007);// GetClockRate
    FBReq[3] = LE32(8);
    FBReq[4] = 0;
    FBReq[5] = LE32(clock_id);
    FBReq[6] = 0;
    FBReq[7] = 0;

    arm_flush_cache((intptr_t)FBReq, 32);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);

    return LE32(FBReq[6]);
}

uint32_t set_clock_rate(uint32_t clock_id, uint32_t speed)
{
    FBReq[0] = LE32(4*9);       // Length
    FBReq[1] = 0;               // Request
    FBReq[2] = LE32(0x00038002);// SetClockRate
    FBReq[3] = LE32(12);
    FBReq[4] = 0;
    FBReq[5] = LE32(clock_id);
    FBReq[6] = LE32(speed);
    FBReq[7] = 0;
    FBReq[8] = 0;

    arm_flush_cache((intptr_t)FBReq, 36);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);

    return LE32(FBReq[6]);
}

void get_vc_memory(void **base, uint32_t *size)
{
    FBReq[0] = LE32(4*8);
    FBReq[1] = 0;
    FBReq[2] = LE32(0x00010006);
    FBReq[3] = LE32(8);
    FBReq[4] = 0;
    FBReq[5] = 0;
    FBReq[6] = 0;
    FBReq[7] = 0;

    arm_flush_cache((intptr_t)FBReq, 32);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);

    if (base) {
        *base = (void *)(intptr_t)LE32(FBReq[5]);
    }

    if (size) {
        *size = LE32(FBReq[6]);
    }
}

struct Size get_display_size()
{
    struct Size sz;

    FBReq[0] = LE32(4*8);
    FBReq[1] = 0;
    FBReq[2] = LE32(0x00040003);
    FBReq[3] = LE32(8);
    FBReq[4] = 0;
    FBReq[5] = 0;
    FBReq[6] = 0;
    FBReq[7] = 0;

    arm_flush_cache((intptr_t)FBReq, 32);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);

    sz.width = LE32(FBReq[5]);
    sz.height = LE32(FBReq[6]);

    return sz;
}

uint32_t enable_unicam_domain()
{
    FBReq[0] = LE32(4 * 8);      // Length
    FBReq[1] = 0;                // Request
    FBReq[2] = LE32(0x00038030); // SetClockRate
    FBReq[3] = LE32(8);
    FBReq[4] = 0;
    FBReq[5] = LE32(14); // unicam1
    FBReq[6] = LE32(1);
    FBReq[7] = 0;

    arm_flush_cache((intptr_t)FBReq, 32);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);

    return LE32(FBReq[6]);
}

void init_display(struct Size dimensions, void **framebuffer, uint32_t *pitch)
{
    int c = 1;
    int pos_buffer_base = 0;
    int pos_buffer_pitch = 0;

    FBReq[c++] = 0;                 // Request
    FBReq[c++] = LE32(0x48003);     // SET_RESOLUTION
    FBReq[c++] = LE32(8);
    FBReq[c++] = 0;
    FBReq[c++] = LE32(dimensions.width);
    FBReq[c++] = LE32(dimensions.height);

    FBReq[c++] = LE32(0x48004);          // Virtual resolution: duplicate physical size...
    FBReq[c++] = LE32(8);
    FBReq[c++] = 0;
    FBReq[c++] = LE32(dimensions.width);
    FBReq[c++] = LE32(dimensions.height);

    FBReq[c++] = LE32(0x48005);   // Set depth
    FBReq[c++] = LE32(4);
    FBReq[c++] = LE32(0);
    FBReq[c++] = LE32(16);

    FBReq[c++] = LE32(0x40001); // Allocate buffer
    FBReq[c++] = LE32(8);
    FBReq[c++] = LE32(0);
    pos_buffer_base = c;
    FBReq[c++] = LE32(64);
    FBReq[c++] = LE32(0);

    FBReq[c++] = LE32(0x40008); // Get pitch
    FBReq[c++] = LE32(4);
    FBReq[c++] = LE32(0);
    pos_buffer_pitch = c;
    FBReq[c++] = LE32(0);

    FBReq[c++] = 0;

    FBReq[0] = LE32(c << 2);

    arm_flush_cache((intptr_t)FBReq, c * 4);
    mbox_send(8, mmu_virt2phys((intptr_t)FBReq));
    mbox_recv(8);
    arm_dcache_invalidate((intptr_t)FBReq, c*4);

    uint32_t _base = LE32(FBReq[pos_buffer_base]);
    uint32_t _pitch = LE32(FBReq[pos_buffer_pitch]);

    if ((_base & 0xc0000000) == 0x40000000)
    {
        // Cached buffer
    }
    else if ((_base & 0xc0000000) == 0xc0000000)
    {
        // Uncached buffer
    }
    _base &= ~0xc0000000;

    if (framebuffer)
        *framebuffer = (void*)(intptr_t)_base;

    if (pitch)
        *pitch = _pitch;
}

#define PL011_ICR_FLAGS (PL011_ICR_RXIC|PL011_ICR_TXIC|PL011_ICR_RTIC|PL011_ICR_FEIC|PL011_ICR_PEIC|PL011_ICR_BEIC|PL011_ICR_OEIC|PL011_ICR_RIMIC|PL011_ICR_CTSMIC|PL011_ICR_DSRMIC|PL011_ICR_DCDMIC)

#define DEF_BAUD 115200

#define PL011_DIVCLOCK(baud, clock)     ((clock * 4) / baud)
#define PL011_BAUDINT(baud, clock)      ((PL011_DIVCLOCK(baud, clock) & 0xFFFFFFC0) >> 6)
#define PL011_BAUDFRAC(baud, clock)     ((PL011_DIVCLOCK(baud, clock) & 0x0000003F) >> 0)

#define GPIO_BASE                                       (ARM_PERIIOBASE + 0x200000)
#define GPFSEL1                                         (GPIO_BASE + 0x4)
#define GPPUD                                           (GPIO_BASE + 0x94)
#define GPPUDCLK0                                       (GPIO_BASE + 0x98)

#ifdef PISTORM_ANY_MODEL

void setup_serial()
{
    of_node_t *e = NULL;
    int async = 0;

    serial_up = 1;

    e = dt_find_node("/emu68/diag");
    if (e)
    {
        if (dt_find_property(e, "fast-serial")) {
            fast_serial = 1;
            fastSerial_init();
        }
        else {
            fast_serial = 0;
        }

        if (dt_find_property(e, "async-log")) {
            async = 1;
        }
    }

    if (async) {
        q_buffer = tlsf_malloc(tlsf, Q_SIZE);
        q_head = 0;
        q_tail = 0;
    }
}

#else

void setup_serial()
{
    unsigned int        uartvar;
    unsigned const int uartbaud = 115200;
    unsigned int uartclock;
    unsigned int uartdivint;
    unsigned int uartdivfrac;

    uartclock = get_clock_rate(2);

    wr32le(PL011_0_BASE + PL011_CR, 0);

    uartvar = rd32le(GPFSEL1);
    uartvar &= ~(7<<12);                        // TX on GPIO14
    uartvar |= 4<<12;                           // alt0
    uartvar &= ~(7<<15);                        // RX on GPIO15
    uartvar |= 4<<15;                           // alt0
    wr32le(GPFSEL1, uartvar);

    /* Disable pull-ups and pull-downs on rs232 lines */
    wr32le(GPPUD, 0);

    for (uartvar = 0; uartvar < 150; uartvar++) __asm__ volatile ("nop");

    wr32le(GPPUDCLK0, (1 << 14)|(1 << 15));

    for (uartvar = 0; uartvar < 150; uartvar++) __asm__ volatile ("nop");

    wr32le(GPPUDCLK0, 0);

    wr32le(PL011_0_BASE + PL011_ICR, PL011_ICR_FLAGS);
    uartdivint = PL011_BAUDINT(uartbaud, uartclock);
    wr32le(PL011_0_BASE + PL011_IBRD, uartdivint);
    uartdivfrac = PL011_BAUDFRAC(uartbaud, uartclock);
    wr32le(PL011_0_BASE + PL011_FBRD, uartdivfrac);
    wr32le(PL011_0_BASE + PL011_LCRH, PL011_LCRH_WLEN8|PL011_LCRH_FEN);           // 8N1, Fifo enabled
    wr32le(PL011_0_BASE + PL011_CR, PL011_CR_UARTEN|PL011_CR_TXE|PL011_CR_RXE);   // enable the uart, tx and rx

    for (uartvar = 0; uartvar < 150; uartvar++) __asm__ volatile ("nop");

    serial_up = 1;
}

#endif

bool is_serial_up()
{
    return serial_up;
}
