#ifndef FROST_KLONOS_H
#define FROST_KLONOS_H
/* KLONOS ("OVERSAMPLED CENTAUR"): a Klon Centaur-style overdrive (see effects/drives/drives.c klon)
 * whose dirt path runs above the sample rate instead of plain clipping. OS picks the dirt path's
 * anti-aliasing: 2X / 3X linearly interpolate the drive up and box-average the clipped result back
 * down (the cheap interpolation, softening the top octave); HB runs it through a halfband IIR pair at
 * 2x (proper image rejection and anti-alias, no interpolation smear); HB+AA adds ADAA1 to the HB
 * clippers; AA2 keeps the cheap 2x interpolation but clips with ADAA1 (a lighter anti-alias than HB+AA).
 * Parameters: GAIN, TREBLE, OUTPUT, OS (2X/3X/HB/HB+AA/AA2), INSTR (last, GTR/BASS). Per-instance
 * state only; no workspace. The state grows to 16 floats, still inside the 152-byte slot union. */
#include "../common/frost_dsp.h"
#include "../common/block.h"
#define FROST_KLONOS_STATE 16u
/* z: [0] the 400 Hz pre-filter, [1] the 4500 Hz low-pass, [2] the tone shelf, [3] the 20 Hz output
 * high-pass, [4..6] the BASS split (lp, sub, aux), [7] the interpolation history (previous sample),
 * [8..10] the halfband up-filter state (HB/HB+AA), [11..13] the halfband down-filter state,
 * [14] the ADAA1 soft-clipper previous input, [15] the ADAA1 germanium-clipper previous input. */
typedef struct { float z[FROST_KLONOS_STATE]; } FrostKlonOs;
void frost_klonos_reset(FrostKlonOs *s);
float frost_klonos_sample(FrostKlonOs *s,float x,const float *p);
/* Settled block entry (bit-identical to the per-sample path). */
void frost_klonos_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif