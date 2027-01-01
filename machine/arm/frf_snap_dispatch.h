/* Save states of a running WHDLoad game: OSD, core 0 and core 3 entry points. */
#ifndef FRF_SNAP_DISPATCH_H
#define FRF_SNAP_DISPATCH_H
#include <stddef.h>
#include <stdint.h>
#include "frf_snap_vcia.h"
#ifdef FRF_SNAP_DEV_CAPTURE
unsigned frf_snap_take_request(void);
int frf_snap_request_slot(unsigned slot);
int frf_snap_request_load(unsigned slot);
unsigned frf_snap_slot_count(void);
unsigned frf_snap_slot_used(unsigned slot);
int frf_snap_slot_status(void);
int frf_snap_capture_dispatch(void *ctx,size_t ctx_bytes,uint32_t pc,unsigned op);
/* The CPU side (ExecutionLoop.c). own() says whether an address is the game's.
   save_check: 1 when this context can be kept. load_merge: the saved context
   into the live one, 0 when the live one cannot be left right now. */
int frf_snap_cpu_save_check(const void *ctx,size_t bytes);
int frf_snap_cpu_load_merge(void *live,const void *saved,size_t bytes);
int frf_snap_cpu_owned(uint32_t a);
void frf_snap_jit_reset(void);
void frf_snap_os_sample(void);
void frf_snap_reset_session(void);
void frf_game_service(uint32_t pc);             /* CPU0, the 68k between two instructions */
int frf_vcia_snapshot_capture(struct frf_vcia_snapshot *dst);
int frf_vcia_snapshot_restore_if_idle(const struct frf_vcia_snapshot *s);
void frf_vcia_snapshot_rebase(uint64_t pause_ticks);
void emu68_raise_snap(void);
#endif
#endif
