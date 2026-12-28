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
 *   AA2/AA4    N-times linear interpolation with ADAA1 ("fast ADAA2") on both clippers
 *   A22        2x interpolation with ADAA2 true on both clippers
 *   A3f        3x interpolation with fast ADAA3 (a simplified ADAA3: the soft clip of the
 *              three-sample moving average) on both clippers
 * HORSE additionally has OS 0 = STOCK: its own 48k path with ADAA1, unchanged, and
 * OS 7..10 = the OSFIR modes (effects/common/horse_os_fir.h). The halfband modes
 * (HB/HB4X/HB+AA), AA3 and A2t were removed 2026-12-28 to fit the module in the
 * effect memory pool; centaur_hb went with them.
 *
 * State (float slots, per instance; the caller passes the right pointers):
 *   ADAA1: 1 float per clipper (previous input)          -> frost_soft_clip_aa / frost_germanium_clip_aa
 *   ADAA2 true: 1 float per clipper (previous input)     -> centaur_adaa2_clip
 *   fast ADAA3: 2 floats per clipper (two previous inputs) -> centaur_*_clip_aa3
 *   fast ADAA4: 3 floats per clipper (three previous inputs) -> centaur_*_clip_w4
 *   polyphase FIR: 4 floats (the ring) + 1 float (the write index) -> centaur_fir8_pair
 *   interpolation history: 1 float (previous sample)
 */
#include "../common/frost_dsp.h"

/* The Centaur's two clipper stages (soft silicon then germanium diodes), as in drives.c klon.
 * Plain (the x2f dirt path) or with ADAA1 (AA2/AA4): the antiderivative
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

/* 2026-12-28: the 9-tap replacement for the 8-tap pair (x2f / pw4). Hamming-windowed sinc,
 * cutoff 23.04 kHz at 96 kHz: preserves 0..23 kHz, rejects the 24..48 kHz images at ~-30..-38 dB
 * (better than the 8-tap at 36..46 kHz; the 8-tap's perfect null at fs/2 is a structural
 * even-length symmetry the odd-N 9-tap lacks -- no null at exactly fs/2). fc = 0.24*fs avoids
 * the windowed-sinc zeros at k = 0,2,6,8 (fc = pi/2 with an odd center at integer 4 would zero
 * them). Symmetric h[k] = h[8-k], sum 2.0 (the interpolation gain; zero-stuffing halves the
 * level, so the clipper still sees full drive):
 *   h = [-0.003155761, -0.044609537, 0.021470688, 0.547910138, 0.956768943,
 *        0.547910138, 0.021470688, -0.044609537, -0.003155761]
 * centaur_fir9_pair is the pre-add-folded 2x polyphase pair, odd-N: the even arm folds to two
 * symmetric pairs plus the lone center tap -- h0*(x0+x4) + h2*(x1+x3) + h4*x2; the odd arm to
 * two pairs -- h1*(x0+x3) + h3*(x1+x2). Five muls and six adds per input sample (the 8-tap fold:
 * four muls + seven adds -- the same op budget), verified against the unfolded dots bit-for-bit
 * on 4000 random samples (tools/design_fir9.py). The delay is an 8-float ring (mask wrap):
 * d[w] takes x, *idx the next write index (0..7); x0 = d[w], x1 = d[(w+7)&7], x2 = d[(w+6)&7],
 * x3 = d[(w+5)&7], x4 = d[(w+4)&7]. The ring + index live in the slot's modulation workspace
 * (s->osfir->in_r[0..7] + in_w), freeing the z[12..19] pack for the allpass modes. */
#define FROST_CENTAUR_P9_A (-0.003155761f)   /* h0: the (x0+x4) pair */
#define FROST_CENTAUR_P9_B (0.021470688f)    /* h2: the (x1+x3) pair */
#define FROST_CENTAUR_C9  (0.956768943f)     /* h4: the lone center tap */
#define FROST_CENTAUR_P9_C (-0.044609537f)   /* h1: the odd (x0+x3) pair */
#define FROST_CENTAUR_P9_D (0.547910138f)    /* h3: the odd (x1+x2) pair */
static inline __attribute__((always_inline)) void centaur_fir9_pair(float *d,unsigned *idx,float x,float *u,float *v)
{
    const unsigned w=*idx&7u;
    d[w]=x;
    *idx=(w+1u)&7u;
    const float x0=d[w],x1=d[(w+7u)&7u],x2=d[(w+6u)&7u],x3=d[(w+5u)&7u],x4=d[(w+4u)&7u];
    *u=FROST_CENTAUR_P9_A*(x0+x4)+FROST_CENTAUR_P9_B*(x1+x3)+FROST_CENTAUR_C9*x2;
    *v=FROST_CENTAUR_P9_C*(x0+x3)+FROST_CENTAUR_P9_D*(x1+x2);
}
#endif