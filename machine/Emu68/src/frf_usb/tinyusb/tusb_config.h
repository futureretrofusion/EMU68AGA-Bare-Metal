/* SPDX-License-Identifier: GPL-2.0-only
 * EMU68AGA native USB TinyUSB host configuration.
 * Separate experimental firmware backend. NO public release until hardware tests.
 */
#pragma once
#define CFG_TUSB_MCU OPT_MCU_BCM2837
#define CFG_TUSB_OS OPT_OS_NONE
#define CFG_TUSB_RHPORT0_MODE (OPT_MODE_HOST | OPT_MODE_HIGH_SPEED)
#define CFG_TUH_ENABLED 1
#define CFG_TUH_MAX_SPEED OPT_MODE_HIGH_SPEED
#define CFG_TUH_HUB 4
#define CFG_TUH_DEVICE_MAX 16
/* Pi3B: TinyUSB's Synopsys DWC2 HCD normally reserves only 16 *endpoint
 * records*, not 16 *devices*. Three chained hubs consume up to 6 records
 * (EP0+interrupt status), four connected devices consume at least four EP0
 * records and five HID interfaces consume five more: ~15 before MSC
 * enumeration. A USB flash drive needs EP0 + bulk IN + bulk OUT.
 * This table is SOFTWARE bookkeeping, not the controller's finite
 * hardware-channel count. The HCD schedules channels dynamically. */
#define CFG_TUH_DWC2_ENDPOINT_MAX 64u
/* R12 only provided 256 bytes by default. Several modern controller
 * HID configurations/reports are larger; otherwise the class won't mount
 * and the device appears invisible even after successful USB enumeration. */
#define CFG_TUH_ENUMERATION_BUFSIZE 1024
#define CFG_TUH_HID 8
#define CFG_TUH_MSC 4
#define CFG_TUH_MIDI 4
#define CFG_TUH_MIDI_STREAM_API 0
#define CFG_TUH_MSC_MAXLUN 1
#define CFG_TUSB_MEM_ALIGN __attribute__((aligned(64)))
#define CFG_TUSB_DEBUG 0
#define CFG_TUH_DWC2_DMA_ENABLE 1
#define CFG_TUH_DWC2_SLAVE_ENABLE 0

#define CFG_TUSB_FIFO_HWFIFO_CUSTOM_WRITE 1
#define CFG_TUSB_FIFO_HWFIFO_CUSTOM_READ 1

/* BCM2837 A53 D-cache uses 64-byte lines. GPU bus uses 0xC0000000 alias. */
#define CFG_TUH_MEM_DCACHE_ENABLE 1
#define CFG_TUSB_MEM_DCACHE_LINE_SIZE 64
