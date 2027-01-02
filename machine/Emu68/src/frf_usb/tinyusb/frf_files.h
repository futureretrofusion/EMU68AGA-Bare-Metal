/* SPDX-License-Identifier: GPL-2.0-only
 * ADF and HDF files on a USB drive, for the menu. The menu (core 3) asks, the USB core
 * reads; nothing on either side waits. While `busy` everything in here is the
 * USB core's, else the menu's. Read only. */
#ifndef FRF_FILES_H
#define FRF_FILES_H
#include <stdint.h>
#define FRF_FILES_MAX  1200
#define FRF_FILES_NAME 60
#define FRF_FILES_DEEP 8
#define FRF_FILES_HDFS 4
enum { FK_VOLUME, FK_DIR, FK_ADF, FK_HDF };
enum { FE_NONE, FE_NO_DRIVE, FE_NO_FS, FE_READ, FE_DAMAGED, FE_DEEP, FE_PIECES, FE_NO_AMIGA, FE_FULL };
enum { FQ_NONE, FQ_SCAN, FQ_ENTER, FQ_UP, FQ_LOAD, FQ_ATTACH, FQ_AUTO };       /* FQ_ATTACH: a hard disk file as a drive, or no longer */
struct frf_file { char name[FRF_FILES_NAME]; uint32_t cluster, size, blocks; uint8_t kind, contig; };
struct frf_hdf { char name[FRF_FILES_NAME]; volatile uint8_t on, boot, ro, todo; uint8_t unit; uint32_t cluster; };   /* ro: not to be written to; todo: 1 that has changed, 2 eject */
struct frf_files {
    volatile uint8_t busy, asked, error, loaded;    /* loaded: the image of the last FQ_LOAD is complete */
    volatile uint32_t media;                        /* goes up when a drive comes or goes */
    volatile uint32_t done;                         /* bytes of the image so far */
    uint32_t what; uint8_t *image;                  /* of the question */
    int n, depth, volumes, other;                   /* entries; 0 = the top of a volume; .adf files of another size */
    char path[96];
    uint8_t want;                                   /* what is listed: 0 .adf, 1 .hdf */
    volatile uint8_t autodone;                      /* the HDF folders of the drives there have been gone through */
    struct frf_hdf hdf[FRF_FILES_HDFS];
    struct frf_file f[FRF_FILES_MAX];
};
extern struct frf_files frf_files;
int  frf_files_ask(int question, uint32_t index, uint8_t *image);       /* 0: busy */
const char *frf_files_error_text(int e);
void frf_files_service(void);                                           /* USB core */
/* the drives, frf_tinyusb_msc_bridge.c */
uint32_t frf_msc_unit_sectors(unsigned unit);
int  frf_msc_host_read(unsigned unit, uint32_t lba, uint32_t n);        /* up to 16 sectors; 0: not now */
int  frf_msc_host_poll(const uint8_t **data);                           /* 0 not yet, 1 there, -1 failed */
uint32_t frf_msc_media(void);
int  frf_msc_settled(void);
int  frf_hdf_begin(unsigned k, unsigned unit);                          /* a file as a drive: where it lies, then what it is */
int  frf_hdf_add(unsigned k, uint32_t lba, uint32_t n);                 /* 0: in too many pieces */
uint32_t frf_hdf_lba(unsigned k, uint32_t block);
int  frf_hdf_end(unsigned k, int rdb, uint32_t type, int boot);
void frf_hdf_drop(unsigned k);
void frf_hdf_boot(unsigned k, int boot);
void frf_hdf_write(unsigned k, int on);                                  /* may AmigaOS write to it? Never more than to its drive */
int  frf_hdf_kept_ro(const char *name);                                  /* frf_settings.h: saved as write-protected */
int  frf_folder_add(unsigned unit, const char *name);                   /* a folder AmigaOS can start from; "": the drive itself */
#endif
