/* Opt-in standalone WHDLoad same-session save/restore. */
#ifndef FRF_SNAP_DISPATCH_H
#define FRF_SNAP_DISPATCH_H
#include <stddef.h>
#include <stdint.h>
#include "frf_snap_vcia.h"
#ifdef FRF_SNAP_DEV_CAPTURE
void frf_snap_request_capture(void);
unsigned frf_snap_take_request(void);
void frf_snap_protocol_word(unsigned word);
int frf_snap_request_slot(unsigned slot);
int frf_snap_request_load(unsigned slot);
unsigned frf_snap_slot_count(void);
unsigned frf_snap_slot_used(unsigned slot);
int frf_snap_slot_status(void);
unsigned frf_snap_dirty_mask(void);
unsigned frf_snap_used_mask(void);
int frf_snap_capture_dispatch(void *ctx,size_t ctx_bytes,uint32_t pc,unsigned op);
int frf_snap_cpu_validate(const void *current,const void *saved,size_t bytes,uint32_t pc);
int frf_snap_cpu_address(uint32_t a,int stack);
void frf_snap_jit_reset(void);
int frf_vcia_snapshot_restore_if_idle(const struct frf_vcia_snapshot *s);
void frf_snap_reset_session(void);
int frf_vcia_snapshot_capture(struct frf_vcia_snapshot *dst);
void frf_vcia_snapshot_rebase(uint64_t pause_ticks);
#endif
#endif
