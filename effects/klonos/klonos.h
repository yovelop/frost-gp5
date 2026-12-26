#ifndef FROST_KLONOS_H
#define FROST_KLONOS_H
/* KLONOS ("OVERSAMPLED CENTAUR"): a Klon Centaur-style overdrive (see effects/drives/drives.c klon)
 * whose dirt path runs above the sample rate instead of plain clipping. OS picks the dirt path's
 * anti-aliasing (see effects/common/centaur_os.h for the shared machinery): 2X / 3X linearly
 * interpolate the drive up and box-average the clipped result back down (the cheap interpolation,
 * softening the top octave); HB runs it through a halfband IIR pair at 2x (proper image rejection
 * and anti-alias, no interpolation smear); HB4X cascades the halfband pair at 4x; HB+AA adds ADAA1
 * to the HB clippers; AA2 / AA3 / AA4 keep the cheap N-times interpolation but clip with ADAA1
 * ("fast ADAA2"); A2t clips at the sample rate with ADAA2 true (cubic-knee segment mean, no
 * interpolation); A22 uses 2x interpolation with ADAA2 true; A3f uses 3x interpolation with fast
 * ADAA3 (a simplified ADAA3); x2f uses 2x polyphase 8-tap FIR interpolation (proper image
 * rejection, r8brain-class) with plain clippers; pw4 adds fast ADAA4 (the soft clip of the
 * four-sample moving average) to the x2f path -- the cleanest oversampled path on the fold metric.
 * Parameters: GAIN, TREBLE, OUTPUT, OS (2X/3X/HB/HB4X/HB+AA/AA2/AA3/AA4/A2t/A22/A3f/x2f/pw4),
 * INSTR (last, GTR/BASS). Per-instance state only; no workspace. The state stays at 34 floats
 * (136 bytes): x2f / pw4 reuse the HB4X halfband slots (z[16..23] for the 8-tap FIR delay) and
 * the ADAA2/ADAA3 slots (z[28..33] for pw4's fast ADAA4 state) -- those modes never run together. */
#include "../common/centaur_os.h"
#include "../common/block.h"
#define FROST_KLONOS_STATE 34u
/* z: [0] the 400 Hz pre-filter, [1] the 4500 Hz low-pass, [2] the tone shelf, [3] the 20 Hz output
 * high-pass, [4..6] the BASS split (lp, sub, aux), [7] the interpolation history (previous sample),
 * [8..10] the halfband up-filter state (HB/HB+AA, 2x), [11..13] the halfband down-filter state (2x),
 * [14] the ADAA1 soft-clipper previous input, [15] the ADAA1 germanium-clipper previous input,
 * [16..18] the HB4X halfband up-filter state, stage 1 (48->96 kHz), [19..21] stage 2 (96->192 kHz),
 * [22..24] the HB4X halfband down-filter state, stage 1 (192->96 kHz), [25..27] stage 2 (96->48 kHz)
 * -- [16..23] reused by x2f / pw4 as the 8-tap polyphase FIR delay, [28] the ADAA2 true soft-clipper
 * previous input, [29] the ADAA2 true germanium-clipper previous input, [30..31] the fast ADAA3
 * soft-clipper previous inputs, [32..33] the fast ADAA3 germanium-clipper previous inputs --
 * [28..33] reused by pw4 as the fast ADAA4 state (soft z[28..30], germanium z[31..33]). */
typedef struct { float z[FROST_KLONOS_STATE]; } FrostKlonOs;
void frost_klonos_reset(FrostKlonOs *s);
float frost_klonos_sample(FrostKlonOs *s,float x,const float *p);
/* Settled block entry (bit-identical to the per-sample path). */
void frost_klonos_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);
#endif