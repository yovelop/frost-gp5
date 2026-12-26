#ifndef FROST_CENTAUR_OS_H
#define FROST_CENTAUR_OS_H
/* Shared anti-aliasing machinery for the Centaur-style dirt paths run above the sample rate
 * (KLONOS effects/klonos and HORSE effects/drives klon). Both models clip with the same two
 * stages (soft silicon then germanium diodes); the OS selector picks how the dirt path runs
 * above the sample rate. Values are normalized: 1.0 ~ a hot pickup peak.
 *
 * OS modes (the pedal's OS switch, stepped):
 *   2X / 3X   linear interpolation up, plain clippers, box-average down (the cheap path)
 *   HB        zero-stuff up through a halfband IIR pair at 2x, plain clippers, halfband down
 *   HB4X      the same halfband pair cascaded at 4x (two 2x stages: 48->96->192 and back)
 *   HB+AA     the HB path with ADAA1 on both clippers
 *   AA2/AA3/AA4   N-times linear interpolation with ADAA1 ("fast ADAA2") on both clippers
 *   A2t       no interpolation: ADAA2 true (cubic-knee segment mean) on both clippers, 48k
 *   A22       2x interpolation with ADAA2 true on both clippers
 *   A3f       3x interpolation with fast ADAA3 (a simplified ADAA3: the soft clip of the
 *             three-sample moving average) on both clippers
 *   x2f       2x polyphase 8-tap FIR interpolation (proper image rejection, r8brain-class)
 *             with plain clippers
 *   pw4       the x2f path with fast ADAA4 (the soft clip of the four-sample moving
 *             average) on both clippers -- the cleanest oversampled path
 * HORSE additionally has OS 0 = STOCK: its own 48k path with ADAA1, unchanged.
 *
 * State (float slots, per instance; the caller passes the right pointers):
 *   halfband up/down: 3 floats each (transposed DF-II)
 *   ADAA1: 1 float per clipper (previous input)          -> frost_soft_clip_aa / frost_germanium_clip_aa
 *   ADAA2 true: 1 float per clipper (previous input)     -> centaur_adaa2_clip
 *   fast ADAA3: 2 floats per clipper (two previous inputs) -> centaur_*_clip_aa3
 *   fast ADAA4: 3 floats per clipper (three previous inputs) -> centaur_*_clip_w4
 *   polyphase FIR: 8 floats (the 8-tap delay)             -> centaur_fir8
 *   interpolation history: 1 float (previous sample)
 */
#include "../common/frost_dsp.h"

/* The halfband low-pass for the HB dirt paths (3rd-order elliptic, cutoff pi/2 at the running
 * rate): at 96 kHz it keeps 0..24 kHz flat (-0.1 dB at the transition), -18 dB at 36 kHz,
 * -60 dB at 45.6 kHz; poles 0.689 and 0.011 (stable). The coefficients are rate-independent
 * (cutoff pi/2 = fs/4): the same filter at 192 kHz cuts at 48 kHz. Transposed DF-II, three
 * state floats; a[0] = 1. Used both to upsample (zero-stuff, then filter: proper image
 * rejection) and to downsample (anti-alias before decimation). HB4X cascades two of these
 * stages (48->96 and 96->192, and back down), so each 2x stage's cutoff sits at the next
 * stage's decimation edge. */
#define FROST_CENTAUR_HB_B0 0.23203f
#define FROST_CENTAUR_HB_B1 0.68371f
#define FROST_CENTAUR_HB_B2 0.68371f
#define FROST_CENTAUR_HB_B3 0.23203f
#define FROST_CENTAUR_HB_A1 0.36577f
#define FROST_CENTAUR_HB_A2 0.47099f
#define FROST_CENTAUR_HB_A3 (-0.00529f)
static inline __attribute__((always_inline)) float centaur_hb(float *z,float x)
{
    float y=FROST_CENTAUR_HB_B0*x+z[0];
    z[0]=FROST_CENTAUR_HB_B1*x-FROST_CENTAUR_HB_A1*y+z[1];
    z[1]=FROST_CENTAUR_HB_B2*x-FROST_CENTAUR_HB_A2*y+z[2];
    z[2]=FROST_CENTAUR_HB_B3*x-FROST_CENTAUR_HB_A3*y;
    return y;
}

/* The Centaur's two clipper stages (soft silicon then germanium diodes), as in drives.c klon.
 * Plain (the 2X/3X/HB/HB4X dirt paths) or with ADAA1 (HB+AA, AA2/AA3/AA4): the antiderivative
 * clips the segment mean between consecutive inputs, cutting fold-back at the cost of state and
 * a gentle top-octave roll-off. */
static inline __attribute__((always_inline)) float centaur_clip(float u)
{
    float v=6.0f*frost_soft_clip(u*(1.0f/6.0f));
    return 0.35f*frost_germanium_clip(v*(1.0f/0.35f))*2.2f;
}
static inline __attribute__((always_inline)) float centaur_clip_aa(float *zs,float *zg,float u)
{
    float v=6.0f*frost_soft_clip_aa(zs,u*(1.0f/6.0f));
    return 0.35f*frost_germanium_clip_aa(zg,v*(1.0f/0.35f))*2.2f;
}

/* ADAA2 true, single stream: the cubic-knee segment mean between the previous input and the
 * current one (the amp-head frost_head_adaa2 mean, bias 0). A true-ADAA2 clipper for a one-sample
 * dirt path: it softens the segment the clipper would square off, at the cost of state and a
 * gentle top-octave roll-off. z[0] = the previous input. */
#define FROST_CENTAUR_HEAD_A1(z) ((z)*(0.33509916f+(z)*(0.1721681f+(z)*0.26165375f)))
static inline __attribute__((always_inline)) float centaur_adaa2_clip(float *z,float x)
{
    float t0=z[0],t1=x;                    /* bias 0: the mean at t = 0 is 0, so cb = 0 */
    float q0=t0*t0,q1=t1*t1;
    float mu;
    if(__builtin_fabsf(t0)<=3.0f && __builtin_fabsf(t1)<=3.0f){
        float su=q0+q1+6.0f,r=(8.0f/3.0f)/su;
        float zu=(q1-q0)*r*(3.0f/8.0f);zu*=zu;
        mu=(t0+t1)*(1.0f/18.0f+(1.0f+FROST_CENTAUR_HEAD_A1(zu))*r);
    }else{
        /* cold: rails, knee crossings (the amp-head slow mean, inlined) */
        float c0=t0>3.0f?3.0f:(t0< -3.0f? -3.0f:t0),c1=t1>3.0f?3.0f:(t1< -3.0f? -3.0f:t1);
        /* both on one rail: the mean is the rail, and the state still advances, as
         * frost_head_adaa2 does */
        if(t0>3.0f && t1>3.0f){z[0]=x;return 1.0f;}
        if(t0< -3.0f && t1< -3.0f){z[0]=x;return -1.0f;}
        float q0c=c0*c0,q1c=c1*c1,rc=(8.0f/3.0f)/(q0c+q1c+6.0f);
        float zc=(q1c-q0c)*rc*(3.0f/8.0f);zc*=zc;
        float mc=(c0+c1)*(1.0f/18.0f+(1.0f+FROST_CENTAUR_HEAD_A1(zc))*rc);
        float d=t1-t0;
        if((c0==t0 && c1==t1) || __builtin_fabsf(d)<1e-3f)return mc;
        float l=c1-c0;
        mu=(l*mc+((t1>3.0f?t1:3.0f)-(t0>3.0f?t0:3.0f))-((t1< -3.0f?t1:-3.0f)-(t0< -3.0f?t0:-3.0f)))/d;
    }
    z[0]=x;
    return mu;
}
/* Apply ADAA2 true to the whole dirt clip chain (both stages), single stream. */
static inline __attribute__((always_inline)) float centaur_clip_adaa2(float *zl,float *zg,float u)
{
    float v=6.0f*centaur_adaa2_clip(zl,u*(1.0f/6.0f));
    return 0.35f*centaur_adaa2_clip(zg,v*(1.0f/0.35f))*2.2f;
}

/* fast ADAA3: a simplified ADAA3 (by analogy with fast ADAA2 = ADAA1): the soft clip of the
 * three-sample moving average, no cubic knee. z[0] = the previous input, z[1] = the one before. */
static inline __attribute__((always_inline)) float centaur_soft_clip_aa3(float *z,float x)
{
    float m=(z[0]+z[1]+x)*(1.0f/3.0f);z[1]=z[0];z[0]=x;
    return frost_soft_clip(m);
}
static inline __attribute__((always_inline)) float centaur_germanium_clip_aa3(float *z,float x)
{
    float m=(z[0]+z[1]+x)*(1.0f/3.0f);z[1]=z[0];z[0]=x;
    return frost_germanium_clip(m);
}
static inline __attribute__((always_inline)) float centaur_clip_aa3(float *zs,float *zg,float u)
{
    float v=6.0f*centaur_soft_clip_aa3(zs,u*(1.0f/6.0f));
    return 0.35f*centaur_germanium_clip_aa3(zg,v*(1.0f/0.35f))*2.2f;
}

/* fast ADAA4: one tap wider than fast ADAA3 -- the soft / germanium clip of the FOUR-sample
 * moving average (no cubic knee). z[0..2] = the three previous inputs per clipper. The wider
 * window deepens the near-Nyquist roll-off, but only helps above the sample rate (at 48k the
 * deep-saturation rails dominate; at 96k the 3rd harmonic stays below Nyquist and the window
 * suppresses it). */
static inline __attribute__((always_inline)) float centaur_soft_clip_w4(float *z,float x)
{
    float m=(z[0]+z[1]+z[2]+x)*(1.0f/4.0f);z[2]=z[1];z[1]=z[0];z[0]=x;
    return frost_soft_clip(m);
}
static inline __attribute__((always_inline)) float centaur_germanium_clip_w4(float *z,float x)
{
    float m=(z[0]+z[1]+z[2]+x)*(1.0f/4.0f);z[2]=z[1];z[1]=z[0];z[0]=x;
    return frost_germanium_clip(m);
}
static inline __attribute__((always_inline)) float centaur_clip_w4(float *zs,float *zg,float u)
{
    float v=6.0f*centaur_soft_clip_w4(zs,u*(1.0f/6.0f));
    return 0.35f*centaur_germanium_clip_w4(zg,v*(1.0f/0.35f))*2.2f;
}

/* 8-tap hamming-windowed sinc, cutoff pi/2 at 96 kHz (preserves 0..24 kHz, rejects the
 * 48..96 kHz images): the proper 2x interpolation filter for x2f / pw4 (r8brain-class
 * polyphase, zero-stuff then convolve). centaur_fir8 pushes x into the 8-float delay and
 * returns the filtered output; the 2x upsample pushes the real sample then a zero. */
#define FROST_CENTAUR_POLY8_0 (-0.010289329f)
#define FROST_CENTAUR_POLY8_1 (-0.045591062f)
#define FROST_CENTAUR_POLY8_2 ( 0.192775618f)
#define FROST_CENTAUR_POLY8_3 ( 0.859303018f)
#define FROST_CENTAUR_POLY8_4 ( 0.859303018f)
#define FROST_CENTAUR_POLY8_5 ( 0.192775618f)
#define FROST_CENTAUR_POLY8_6 (-0.045591062f)
#define FROST_CENTAUR_POLY8_7 (-0.010289329f)
static inline __attribute__((always_inline)) float centaur_fir8(float *d,float x)
{
    d[7]=d[6];d[6]=d[5];d[5]=d[4];d[4]=d[3];d[3]=d[2];d[2]=d[1];d[1]=d[0];d[0]=x;
    return FROST_CENTAUR_POLY8_0*d[0]+FROST_CENTAUR_POLY8_1*d[1]+FROST_CENTAUR_POLY8_2*d[2]
          +FROST_CENTAUR_POLY8_3*d[3]+FROST_CENTAUR_POLY8_4*d[4]+FROST_CENTAUR_POLY8_5*d[5]
          +FROST_CENTAUR_POLY8_6*d[6]+FROST_CENTAUR_POLY8_7*d[7];
}
#endif