/* SPDX-License-Identifier: GPL-2.0-or-later
 * FRF Emu68 standalone USB mass-storage Zorro-II shared transport.
 * Version 1. The 68k guest and big-endian ARM agree on 32-bit words.
 * USB is owned exclusively by CPU1; guest never touches DWC2 registers.
 */
#ifndef FRF_USB_MASS_H
#define FRF_USB_MASS_H
#include <stdint.h>

#define FRF_UM_MAGIC       0x4652554du  /* "FRUM" */
#define FRF_UM_VERSION     1u
#define FRF_UM_VENDOR      0x6d73u
#define FRF_UM_PRODUCT     0x69u
#define FRF_UM_BOARD_BYTES 65536u
#define FRF_UM_SECTOR_SIZE 512u
#define FRF_UM_MAX_SECTORS 16u
/* Additive extension at an unused offset in the 64 KiB Zorro-II FRUM
 * board, leaving the original FRUM v1 header/data and sizeof unchanged.
 * The existing v0.5 AmigaOS driver still sees unit 0 unchanged. */
#define FRF_UM_EXT_OFFSET   0x2200u
#define FRF_UM_EXT_MAGIC    0x46525532u /* "FRU2" */
#define FRF_UM_EXT_VERSION  2u
#define FRF_UM_MAX_UNITS    8u
#define FRF_UM_UNIT_WRITE   (1u<<0)
#define FRF_UM_UNIT_RDB     (1u<<1)
#define FRF_UM_UNIT_HDF     (1u<<2)     /* a hard disk file on a FAT drive */
#define FRF_UM_UNIT_BOOT    (1u<<3)     /* to be started from */
#define FRF_UM_UNIT_FAT     (1u<<4)     /* a FAT drive with a folder to start from: fat95 has to be there before DOS starts */
struct frf_um_ext_unit {
    volatile uint32_t present;
    volatile uint32_t capacity;
    volatile uint32_t sector_size;
    volatile uint32_t media_change;
    volatile uint32_t flags;
    volatile uint32_t slot;
    volatile uint32_t lun;
    volatile uint32_t last_error;
};
struct frf_um_extension {
    volatile uint32_t magic;
    volatile uint32_t version;
    volatile uint32_t count;
    volatile uint32_t request_unit;
    struct frf_um_ext_unit units[FRF_UM_MAX_UNITS];
};
/* behind it: what the driver in the ROM waits for before it mounts partitions. A kernel that does not write it is left alone */
#define FRF_UM_BOOT_OFFSET  0x2380u
#define FRF_UM_BOOT_MAGIC   0x46524231u /* "FRB1" */
struct frf_um_boot {
    volatile uint32_t magic;
    volatile uint32_t ready;            /* every drive there has been looked at */
    volatile uint32_t ms;               /* counts on while the ARM side is at work */
    volatile uint32_t mounted;          /* 68k: partitions mounted */
};


/* the menu's settings on their way to the card (amiga/usbmass/settings.c) */
#define FRF_UM_SAVE_OFFSET  0x2400u
#define FRF_UM_SAVE_MAGIC   0x46525331u /* "FRS1" */
#define FRF_SAVE_OK      1u
#define FRF_SAVE_NO_CARD 2u             /* no SD driver, or it hides the whole card */
#define FRF_SAVE_NO_FILE 3u             /* the kernel's file is not there */
#define FRF_SAVE_LOCKED  4u             /* the driver only reads: unit0=ro */
#define FRF_SAVE_IO      5u
struct frf_um_save {
    volatile uint32_t magic, ask, done, result, offset, spare[3];
    volatile uint8_t block[512];
};

/* the alerts AmigaOS has shown (settings.c puts a listener in front of exec's Alert()) */
#define FRF_UM_ALERT_OFFSET 0x2800u
#define FRF_UM_ALERT_MAGIC  0x46524131u /* "FRA1" */
#define FRF_ALERTS 6u
struct frf_um_alert { uint32_t num, times, task, a5, pc[14]; char name[28], cmd[28]; };
struct frf_um_alerts {
    volatile uint32_t magic, count;     /* count: how many so far; the ring's last is count-1 */
    struct frf_um_alert a[FRF_ALERTS];
};

/* a newer kernel from GitHub, asked for in the menu (amiga/usbmass/update.c): AmigaOS has the network, and the card */
#define FRF_UM_UPDATE_OFFSET 0x2c00u
#define FRF_UM_UPDATE_MAGIC  0x46525531u /* "FRU1" */
enum { FRF_UP_NONE, FRF_UP_LOOKING, FRF_UP_LATEST, FRF_UP_NEWER, FRF_UP_LOADING, FRF_UP_WRITING, FRF_UP_READY, FRF_UP_FAILED };
enum { FRF_UPE_NONE, FRF_UPE_START, FRF_UPE_NET, FRF_UPE_SSL, FRF_UPE_CLOCK, FRF_UPE_HOST, FRF_UPE_CERT, FRF_UPE_HTTP, FRF_UPE_ANSWER,
       FRF_UPE_MEMORY, FRF_UPE_SUM, FRF_UPE_CARD, FRF_UPE_CONFIG, FRF_UPE_KERNEL, FRF_UPE_ROOM, FRF_UPE_WRITE };
#define FRF_UP_LINES 11
#define FRF_UP_WIDTH 68
struct frf_um_update {
    volatile uint32_t magic, ask, done, what;       /* ask goes up; what: 1 look, 2 install what was found */
    volatile uint32_t state, error, detail, percent;
    volatile uint32_t rc, found;                    /* release candidate: this kernel's, the newest one's */
    char repo[48], mark[16], board[8];              /* on GitHub; "-Pi3-RC"; "pi3": its part of config.txt */
    char running[24];                               /* "Pi3 RC66": stands in this kernel's file */
    char tag[40], file[40];                         /* what was found; what it is called on the card */
    char news[FRF_UP_LINES][FRF_UP_WIDTH + 4];
};

#define FRF_UM_IDLE   0u
#define FRF_UM_REQ    1u
#define FRF_UM_BUSY   2u
#define FRF_UM_DONE   3u
#define FRF_UM_ERROR  4u
#define FRF_UM_READ   1u
#define FRF_UM_WRITE  2u  /* 512-byte sector write; same mailbox framing */

struct frf_um_shared {
    volatile uint32_t magic;       /* 0x00 */
    volatile uint32_t version;     /* 0x04 */
    volatile uint32_t bytes;       /* 0x08 */
    volatile uint32_t state;       /* 0x0c */
    volatile uint32_t present;     /* 0x10 (0 absent, 1 media ready) */
    volatile uint32_t capacity;    /* 0x14, 512-byte sectors */
    volatile uint32_t sector_size; /* 0x18 */
    volatile uint32_t media_change;/* 0x1c, static during first boot */
    volatile uint32_t sequence;    /* 0x20, caller increments */
    volatile uint32_t command;     /* 0x24 */
    volatile uint32_t lba;         /* 0x28 */
    volatile uint32_t sectors;     /* 0x2c */
    volatile uint32_t result;      /* 0x30, bytes read or negative error */
    volatile uint32_t completed;   /* 0x34, echoed sequence */
    volatile uint32_t reserved[2]; /* 0x38 */
    uint8_t data[FRF_UM_MAX_SECTORS * FRF_UM_SECTOR_SIZE]; /* 0x40 */
};
typedef char frf_um_data_offset_check[
    (__builtin_offsetof(struct frf_um_shared,data)==64u) ? 1 : -1];
typedef char frf_um_ext_size_check[
    ((FRF_UM_EXT_OFFSET+sizeof(struct frf_um_extension) <= FRF_UM_BOARD_BYTES) &&
     (FRF_UM_EXT_OFFSET >= sizeof(struct frf_um_shared))) ? 1 : -1];
typedef char frf_um_board_size_check[
    (sizeof(struct frf_um_shared) <= FRF_UM_BOARD_BYTES) ? 1 : -1];
#endif
