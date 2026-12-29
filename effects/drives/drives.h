#ifndef FROST_DRIVES_H
#define FROST_DRIVES_H
/* Pedal-inspired overdrive/distortion models (TS808/TS9, BD-2, Klon,
 * Bluesbreaker, OCD, DS-1, RAT, Distortion+). Each kernel implements its own
 * topology: filter placement, clipping element/location, tone network and
 * gain law differ per model (see README.md). Per-instance state only; no
 * workspace. Parameters use the library's human units (knobs 0..100). */
#include "../common/frost_dsp.h"
#include "../common/block.h"
/* 2026-12-26: grown 12 -> 24 for HORSE's oversampling modes (z[12..23]); the other drive models
 * keep z[0..11] and leave z[12..23] zeroed. 2026-12-27: osfir -- HORSE's polyphase-FIR oversampling
 * state (OS 7..10, effects/common/horse_os_fir.h) -- is a pointer to the slot's modulation workspace,
 * set by frost_instance_init_workspace and cleared there; it sits after c[] so frost_drive_reset's
 * memset (z[] + kc.tag, 100 bytes) leaves it in place. FrostDrive = 144 bytes, inside the 152-byte
 * union (SHIMMER's state is the largest): no union growth, frost_chain and the pinned addresses unmoved. */
#define FROST_DRIVE_STATE 24u
struct FrostHorseOsFir;   /* the FIR oversampling state (workspace-backed); defined in effects/common/horse_os_fir.h */
/* z: signal state (cleared by reset). kc/c: knob-derived values (9-slot work). osfir: HORSE OS 7..10. */
typedef struct { float z[FROST_DRIVE_STATE]; FrostKnobCache kc; float c[6]; struct FrostHorseOsFir *osfir; } FrostDrive;
void frost_drive_reset(FrostDrive *s);
float frost_ts_sample(FrostDrive *s,float x,const float *p);
/* Settled block entries (loaded copies: frost_ovl_block, firmware frost_ovl_load). */
void frost_ts_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
void frost_ocd_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
void frost_bd2_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
void frost_klon_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
void frost_bluesbreaker_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
void frost_rat_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
void frost_distplus_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
extern FrostBlockFn frost_ts_block_kernel;   /* layout placeholder */
float frost_bd2_sample(FrostDrive *s,float x,const float *p);
float frost_klon_sample(FrostDrive *s,float x,const float *p);
float frost_bluesbreaker_sample(FrostDrive *s,float x,const float *p);
float frost_ocd_sample(FrostDrive *s,float x,const float *p);
float frost_ds1_sample(FrostDrive *s,float x,const float *p);
float frost_rat_sample(FrostDrive *s,float x,const float *p);
float frost_distplus_sample(FrostDrive *s,float x,const float *p);
/* TS808 OPNR: OpenRig's TS808 (drive.rs sub-model 0) ported operation for operation; its own overlay module. */
float frost_ts808opnr_sample(FrostDrive *s,float x,const float *p);
void frost_ts808opnr_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif
