/* The Amiga's settings a reset takes over. SPDX-License-Identifier: GPL-2.0-only */
#ifndef FRF_MACHINE_SET_H
#define FRF_MACHINE_SET_H
struct frf_machine { int chipset, video, chip; };          /* chip: 512 KB << chip */
extern struct frf_machine frf_machine_next, frf_machine_now;
int  frf_machine_pending(void);
int  frf_machine_apply(void);
void frf_machine_boot(void);
extern volatile int frf_off;
void frf_switch_off(int on);
static const char *const frf_chipset_name[3] __attribute__((unused)) = { "AGA", "ECS", "OCS" };
static const char *const frf_video_name[3] __attribute__((unused)) = { "PAL, 50 Hz", "NTSC, 60 Hz", "NTSC, HDMI as it is" };
static const char *const frf_chip_name[3] __attribute__((unused)) = { "512 KB", "1 MB", "2 MB" };
#endif
