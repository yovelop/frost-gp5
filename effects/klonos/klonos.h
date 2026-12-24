#ifndef FROST_KLONOS_H
#define FROST_KLONOS_H
/* KLONOS ("OVERSAMPLED CENTAUR"): a Klon Centaur-style overdrive (see effects/drives/drives.c klon)
 * whose dirt path runs at 2x or 3x the sample rate instead of ADAA: the drive signal is linearly
 * interpolated up to the high rate, clipped with the plain clippers there (no ADAA state), and
 * box-averaged back down before the 4500 Hz low-pass. The interpolation softens the top octave of
 * the clipped signal; 3X costs more DSP than 2X. Parameters: GAIN, TREBLE, OUTPUT, OS (2X/3X),
 * INSTR (last, GTR/BASS). Per-instance state only; no workspace. */
#include "../common/frost_dsp.h"
#include "../common/block.h"
#define FROST_KLONOS_STATE 8u
/* z: [0] the 400 Hz pre-filter, [1] the 4500 Hz low-pass, [2] the tone shelf, [3] the 20 Hz output
 * high-pass, [4..6] the BASS split (lp, sub, aux), [7] the interpolation history (previous sample). */
typedef struct { float z[FROST_KLONOS_STATE]; } FrostKlonOs;
void frost_klonos_reset(FrostKlonOs *s);
float frost_klonos_sample(FrostKlonOs *s,float x,const float *p);
/* Settled block entry (bit-identical to the per-sample path). */
void frost_klonos_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif