#ifndef FROST_CENTAUR_OS_H
#define FROST_CENTAUR_OS_H
/* Shared anti-aliasing machinery for the Centaur-style dirt paths run above the sample rate
 * (HORSE effects/drives klon; KLONOS folded into HORSE 2026-12-28, its modes live there now).
 * Both clip with the same two stages (soft silicon then germanium diodes); the OS selector
 * picks how the dirt path runs above the sample rate. Values are normalized:
 * 1.0 ~ a hot pickup peak.
 *
 * OS modes (HORSE's OS switch, stepped):
 *   x2f / pw4  2x polyphase 8-tap FIR interpolation (proper image rejection, r8brain-class)
 *              via centaur_fir8_pair: the symmetric filter's two polyphase arms share one
 *              pre-add-folded computation over a 4-float ring buffer (4 muls + 7 adds per
 *              input sample instead of two 8-tap dots); x2f clips plain, pw4 with fast ADAA4
 *   HB        zero-stuff up through a halfband IIR pair at 2x, plain clippers, halfband down
 *   HB4X      the same halfband pair cascaded at 4x (two 2x stages: 48->96->192 and back)
 *   HB+AA     the HB path with ADAA1 on both clippers
 *   AA2/AA3/AA4   N-times linear interpolation with ADAA1 ("fast ADAA2") on both clippers
 *   A2t       no interpolation: ADAA2 true (cubic-knee segment mean) on both clippers, 48k
 *   A22       2x interpolation with ADAA2 true on both clippers
 *   A3f       3x interpolation with fast ADAA3 (a simplified ADAA3: the soft clip of the
 *             three-sample moving average) on both clippers
 * HORSE additionally has OS 0 = STOCK: its own 48k path with ADAA1, unchanged, and
 * OS 12..15 = the OSFIR modes (effects/common/horse_os_fir.h).
 *
 * State (float slots, per instance; the caller passes the right pointers):
 *   halfband up/down: 3 floats each (transposed DF-II)
 *   ADAA1: 1 float per clipper (previous input)          -> frost_soft_clip_aa / frost_germanium_clip_aa
 *   ADAA2 true: 1 float per clipper (previous input)     -> centaur_adaa2_clip
 *   fast ADAA3: 2 floats per clipper (two previous inputs) -> centaur_*_clip_aa3
 *   fast ADAA4: 3 floats per clipper (three previous inputs) -> centaur_*_clip_w4
 *   polyphase FIR: 4 floats (the ring) + 1 float (the write index) -> centaur_fir8_pair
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
 * Plain (the x2f/HB/HB4X dirt paths) or with ADAA1 (HB+AA, AA2/AA3/AA4): the antiderivative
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

/* The 8-tap hamming-windowed sinc interpolation filter (cutoff pi/2 at 96 kHz: preserves
 * 0..24 kHz, rejects the 48..96 kHz images), symmetric h[k] = h[7-k]:
 *   h = [-0.010289329, -0.045591062, 0.192775618, 0.859303018,
 *         0.859303018, 0.192775618, -0.045591062, -0.010289329]   (sum 1.9924 ~ 2: the
 *   interpolation gain; zero-stuffing halves the level, so the clipper still sees full drive).
 * centaur_fir8_pair is the pre-add-folded 2x polyphase pair (x2f / pw4): zero-stuff then
 * convolve splits into the two polyphase arms -- the even arm (the real sample) reads the
 * even taps h0, h2, h4, h6, the odd arm (the zero-stuffed substep) the odd taps h1, h3, h5, h7,
 * which the symmetry makes the even taps reversed. With s1 = x0+x3, s2 = x1+x2, d1 = x0-x3,
 * d2 = x1-x2 over the current and past samples x0..x3, both arms share
 *   A = P*s1 + Q*s2  (P = (h0+h6)/2, Q = (h2+h4)/2)   and   B = R*d1 + T*d2  (R = (h0-h6)/2,
 *   T = (h2-h4)/2):  u = A+B, v = A-B. Four muls and seven adds per input sample instead of
 * two 8-tap dots (16 muls, 14 adds) and eight delay shifts -- the same filter, the same
 * response, verified against the unfolded dots to float rounding (max diff 6e-8). The delay
 * is a 4-float ring buffer (mask wrap): d[w] takes x, *idx is the next write index (a float
 * holding 0..3); x0 = d[w], x1 = d[(w+3)&3], x2 = d[(w+2)&3], x3 = d[(w+1)&3]. */
#define FROST_CENTAUR_P8_A (-0.027940197f)   /* (h0+h6)/2 */
#define FROST_CENTAUR_P8_B (0.5260393f)      /* (h2+h4)/2 */
#define FROST_CENTAUR_P8_C (0.017650867f)    /* (h0-h6)/2 */
#define FROST_CENTAUR_P8_D (-0.3332637f)     /* (h2-h4)/2 */
static inline __attribute__((always_inline)) void centaur_fir8_pair(float *d,float *idx,float x,float *u,float *v)
{
    const unsigned w=(unsigned)*idx;
    d[w&3u]=x;
    *idx=(float)((w+1u)&3u);
    const float x0=d[w&3u],x1=d[(w+3u)&3u],x2=d[(w+2u)&3u],x3=d[(w+1u)&3u];
    const float s1=x0+x3,s2=x1+x2,t1=x0-x3,t2=x1-x2;
    const float a=FROST_CENTAUR_P8_A*s1+FROST_CENTAUR_P8_B*s2;
    const float b=FROST_CENTAUR_P8_C*t1+FROST_CENTAUR_P8_D*t2;
    *u=a+b;   /* the even substep: the real sample, filtered up */
    *v=a-b;   /* the odd substep: the zero-stuffed one */
}
#endif