#ifndef FROST_HORSE_OS_FIR_H
#define FROST_HORSE_OS_FIR_H
/* HORSE FIR oversampling, the four variants picked from the horse_os_fir study
 * (download/horse_os_fir_variants.csv, report horse_fir_os_report.pdf). Drop-in for
 * effects/common/: the Centaur dirt path (HORSE klon, centaur_os.h clippers)
 * runs above the sample rate through a proper polyphase FIR pair instead of the
 * halfband / linear-interpolation OS paths. Kaiser beta 9, fc 24 kHz, unity in-band
 * gain through every chain.
 *
 * 2026-12-28 optimization (horse_2x_fir64_opt.csv study): the 2x pair is now a TRUE
 * halfband filter (odd N: 15 for 2X_16, 95 for 2X_96 -> alternate taps are exact
 * zeros, max |.| < 3e-17), so the odd 96k outputs are a pure scaled delay of the
 * input (h[center]) and the even ones a symmetric arm convolution folded by
 * pre-add (M/2 MACs + M/2 adds instead of M). The decimator reads the clipped even
 * grid the same way plus the center tap on the odd grid. ADAA1 stays on both
 * clippers, in the same order (even output, then odd). Dirt-path alias metrics
 * match the plain designs within ~0.4 dB (the fold changes rounding by <=1.6e-7);
 * fold/alias/spectrogram re-measured in build/spectrograms/5_0/. The 1.5x pair keeps its ring
 * buffers too (mask instead of mod / memmove shifts, ~10-20k cycles/block of real shift
 * traffic saved); and its filters are redesigned ODD-N (33/63 taps, 2026-12-28): with
 * 2fc/fs = 1/3 and odd centers == 1 (mod 3), every 3rd tap is an exact zero, so chain
 * A's center phase is a pure scaled delay (one mul) and chain B's phases skip their
 * zero taps (hr_dot_z3). Passbands match the original designs (<= -1.7 dB at 20 kHz);
 * stopbands meet or beat them (15X_32: -66.9 at 36k, -103.5 at 48k; 15X_64: -86.2 at
 * 30k, -108.2 at 36k). Verified bit-exact vs the all-unfolded hr_dot.
 *
 * The four variants (measured on the HORSE dirt path at gain 60, dirt signal after the
 * 4.5 kHz post-filter; alias = non-harmonic residue of 5/10/15/20 kHz tones, dB):
 *
 *   variant      rate    FIR        stopband (design)          fold  lat     cost_est_cycles
 *   OSFIR_2X_16  96 kHz  HB 15t     36k -34, 44k -104 dB      -48.7  0.15ms  39500 plain / 47600 AA
 *   OSFIR_2X_96  96 kHz  HB 95t     30k -97, 40k -143 dB      -46.8  0.98ms  47200 plain / 55300 AA
 *   OSFIR_15X_32 72 kHz  odd 33t    36k -67, 48k -104 dB      -45.6  0.22ms  38200 plain / 44200 AA
 *   OSFIR_15X_64 72 kHz  odd 63t    30k -86, 36k -108 dB      -45.6  0.44ms  40900 plain / 46900 AA
 *   with ADAA1 on both clippers the alias drops another ~8..24 dB (2X_96 dirt: -39/-36
 *   dB at 5/10 kHz) at the cost above. STOCK reference 34600 cycles. Use: 2X_96+AA = cleanest, 15X_64+AA
 *   = best clean/cost ratio, 2X_16 = the cheap one, 15X_32 = the cheapest of the four.
 *   (the 15X rows are the odd-N redesign: alias re-measured on the STFT fold metric at
 *   GAIN 60 -- 15X_32 -58.7 / 15X_64 -61.4 TOTAL vs the old even-N designs' -58.9 / -61.0;
 *   build/spectrograms/5_0/alias_table_horsefold_15x_odd.md).
 *
 * In HORSE (effects/drives klon) these are the OS modes 7..10 (2X_16, 2X_96, 15X_32,
 * 15X_64), ADAA1 on. The state (FrostHorseOsFir) lives in the slot's modulation
 * workspace, reached through FrostDrive.osfir (set by frost_instance_init_workspace);
 * HORSE is a modulation-class effect so each instance owns one workspace object.
 *
 * Cost model (engine/load_costs.h convention, Cortex-M4, per 64-sample 48k block):
 *   base 28000 + FIR MACs x 2.0 cyc (M4 float) + adds x 1.0 (pre-add folds) +
 *   muls x 2.0 + clipper calls x (75 plain / 138 AA), clips = 128 (2x) / 96 (1.5x).
 *   2x halfband per sample: M MACs (M/2 up + M/2 down), M adds, 3 muls (up gain,
 *   odd up, decimator center) -- M = 8 (2X_16) / 48 (2X_96). The 1.5x pair is the
 *   odd-N redesign: chain A's center phase is a scaled delay (1 mul/output; the other
 *   two phases 11 / 21 taps), chain B skips its every-3rd zero taps (hr_dot_z3) and
 *   adds its center tap as one scaled term: 1408 MACs + 64 muls (15X_32) / 2688 MACs
 *   + 64 muls (15X_64) per block; the ring-buffer shifts are real savings on top
 *   (not counted).
 *
 *   MEASURED on the pedal 2026-12-28 (tools/measure_horse_os.py, ~95 load-window phases
 *   per mode against the empty-chain baseline): the model above understates the real cost
 *   ~10x per tap. The marginal 2X_16 -> 2X_96 step (identical base and clippers, only the
 *   FIR taps differ) measured 76,421 cyc/block; the model predicts 7,700 -- ~30 cyc per
 *   extra tap, not the 2-3 the ideal-ALU pricing assumed. The bottleneck is the per-tap
 *   overhead, not the MAC count. The coefficient placement is NOT the lever: moving the 2x
 *   arm tables from .rodata (flash) to .data (RAM) measured slightly WORSE (2XF96 +2.8 %,
 *   2XF16 +0.8 %, growing with the tap count) -- the flash reads were already cheap (the
 *   flash cache), and the RAM tables contend with the ring-buffer reads in the L1. The
 *   MAC-reducing optimizations (the pre-add fold, the hr_dot_z3 zero-skip) cut the MAC count
 *   the model prices, but never touch the per-tap overhead that dominates -- they went to
 *   waste. The lever is the cheaper per-tap access, taken mode-specifically (measured):
 *   hr_dot and the deep 2x arm (2X_96) walk their rings with pointers (p descending from
 *   the newest slot, q ascending from M-1 below it, split at one wrap point computed per
 *   sample) -- mask-free, bit-exact vs the indexed forms (same accumulation order; proved
 *   exhaustively on the host): hr_dot measured -5.1 / -7.5 % (1.5XF32 / 1.5XF64), the deep
 *   arm -2.4 % (2XF96). The shallow arm (2X_16, hp = 4) keeps the indexed form: the split
 *   setup (the wrap computation, the two loop preambles, the pointer spills into the
 *   register-starved inlined context) outweighs the 4-iteration loop (+10 % measured).
 *   The measured per-mode costs are frost_load_horse_os in engine/load_costs.h.
 *
 * State: FrostHorseOsFir, 228 floats + 11 counters (956 B) covering all four variants.
 * The rings are power-of-2 (64/32) so the wrap is a mask; in_r/ue_r/uo_r serve the 2x
 * halfband path (in_r depth 64 covers the 48-tap arm and the 23-sample odd delay;
 * ue_r 64 covers the 48-tap down arm; uo_r 32 covers the 24-sample down odd delay),
 * ua_r/ub_r the 1.5x chains (depths 32 cover the 22/32-tap phases). Call
 * horse_osfir_reset() on preset load AND when switching variant (the rings, counters
 * and the 1.5x commutator state are per-variant). zs/zg = the two ADAA1 clipper
 * state floats shared with the rest of the effect (as klonos.c z[14]/z[15]). */

#include "frost_dsp.h"
#include "centaur_os.h"

/* ---- FIR coefficients. ----
 * 2x (HB15 / HB95): true halfband, Kaiser beta 9, fc 24 kHz, fs 96 kHz, odd N.
 * The even taps h[0],h[2],...,h[N-1] form the symmetric arm (M = (N+1)/2 taps);
 * only its first half is stored (a[i] = a[M-1-i], so the pre-add fold uses one
 * coefficient per pair). HOSFIR_C* = the center tap h[(N-1)/2]: the odd 96k
 * outputs are 2*c*x delayed by (c-1)/2 input samples, and the decimator adds
 * c*u_odd delayed by (c+1)/2. sum(h) = 1 (dc gain); the up chain carries the
 * 2x interpolation gain, the decimator the raw design (unity in-band, verified
 * against scipy upfirdn: fold diff <= 2e-15, chain gain 1.000006 / 1.000002). */

/* 2x HB15 (N=15, center 7): half-arm 4 taps (a[i] = h[2i], i < 4), M=8, odd-up delay 3, down odd delay 4. */
static const float HOSFIR_A15[4]={
  -0.000041584f,0.005143775f,-0.046921409f,0.291805666f,
};
#define HOSFIR_C15 0.500027103f

/* 2x HB95 (N=95, center 47): half-arm 24 taps, M=48, odd-up delay 23, down odd delay 24. */
static const float HOSFIR_A95[24]={
  -0.000006193f,0.000022939f,-0.000055892f,0.000113671f,-0.000207470f,0.000351367f,
  -0.000562613f,0.000861899f,-0.001273667f,0.001826524f,-0.002553895f,0.003495146f,
  -0.004697544f,0.006219690f,-0.008137607f,0.010555672f,-0.013626938f,0.017592890f,
  -0.022867202f,0.030231712f,-0.041368664f,0.060670108f,-0.104283605f,0.317699435f,
};
#define HOSFIR_C95 0.500000473f

/* 1.5x (odd-N redesign, fs 144 kHz, 2026-12-28): N = 33 / 63 -- odd centers 16 / 31,
 * both == 1 (mod 3) -- with 2fc/fs = 1/3, so every tap at k == center (mod 3), k !=
 * center, is an exact zero (firwin sinc zeros, max |.| <= 1.3e-17; the tables carry
 * exact 0.0f there). Kaiser beta 9 / 8, fc 24 kHz: passbands match the original
 * even-N designs (-1.7 / -0.2 dB at 20 kHz), stopbands meet or beat them (15X_32:
 * -66.9 at 36k, -103.5 at 48k; 15X_64: -86.2 at 30k, -108.2 at 36k). Chain A's center
 * phase (phase 1: k = center lands at the stride-3 index j0 = (center-1)/3 = 5 / 10) is
 * then a PURE SCALED DELAY (HOSFIR_D*, one mul); phases 0/2 (11 / 21 taps, no zeros)
 * run plain hr_dot. Chain B's stride-2 phases carry their every-3rd zero taps at the
 * fixed residue j == 2 (mod 3) for B0 / 0 (mod 3) for B1 and run hr_dot_z3; the center
 * tap (odd N) falls in that class for 15X_32 B0 (j=8) and 15X_64 B1 (j=15) --
 * hr_dot_z3 adds it as its own scaled term (HOSFIR_DB*). Verified bit-exact vs the
 * all-unfolded hr_dot on 400-sample random windows (float32). */

/* 1.5x FIR32 (N=33, center 16, 72 kHz, fs 144 kHz design): chain A 11/11 taps (phase 1
 * = scaled delay), chain B 17/16 (center tap in B0 at j=8). */
#define HOSFIR_D32 1.000011921f         /* 3*h[16]: chain A phase 1 scaled-delay gain */
#define HOSFIR_DB32 0.666674614f        /* 2*h[16]: chain B B0 center tap (j=8) */

/* chain A phase 0 (taps 3*h33[0::3]) */
static const float HOSFIR_A32_P0[11]={
  -0.000047264f,0.001976555f,-0.013055572f,0.050388552f,-0.157966122f,0.813399732f,
  0.386887550f,-0.108218931f,0.033347696f,-0.007551064f,0.000832909f,
};

/* chain A phase 2 (taps 3*h33[2::3]): the reverse of phase 0 by the filter's symmetry */
static const float HOSFIR_A32_P2[11]={
  0.000832909f,-0.007551064f,0.033347696f,-0.108218931f,0.386887550f,0.813399732f,
  -0.157966122f,0.050388552f,-0.013055572f,0.001976555f,-0.000047264f,
};

/* chain B phase 0 (taps 2*h33[0::2]): zeros at j == 2 (mod 3) except the center tap j=8 */
static const float HOSFIR_B32_P0[17]={
  -0.000031510f,0.000555273f,0.0f,-0.008703715f,0.022231799f,0.0f,
  -0.105310746f,0.257925034f,0.666674614f,0.257925034f,-0.105310746f,0.0f,
  0.022231799f,-0.008703715f,0.0f,0.000555273f,-0.000031510f,
};

/* chain B phase 1 (taps 2*h33[1::2]): zeros at j == 0 (mod 3); no center tap (16 is even) */
static const float HOSFIR_B32_P1[16]={
  0.0f,0.001317704f,-0.005034043f,0.0f,0.033592369f,-0.072145954f,0.0f,
  0.542266488f,0.542266488f,0.0f,-0.072145954f,0.033592369f,0.0f,
  -0.005034043f,0.001317704f,0.0f,
};

/* 1.5x FIR64 (N=63, center 31, 72 kHz, fs 144 kHz design): chain A 21/21 taps (phase 1
 * = scaled delay), chain B 32/31 (center tap in B1 at j=15). */
#define HOSFIR_D64 1.000026822f         /* 3*h[31]: chain A phase 1 scaled-delay gain */
#define HOSFIR_DB64 0.666684568f        /* 2*h[31]: chain B B1 center tap (j=15) */

/* chain A phase 0 (taps 3*h63[0::3]) */
static const float HOSFIR_A64_P0[21]={
  0.000062395f,-0.000481949f,0.001657894f,-0.004246241f,0.009182924f,-0.017775996f,
  0.031997684f,-0.055482779f,0.097402886f,-0.194222122f,0.823801637f,0.407112747f,
  -0.149975494f,0.080259904f,-0.046259213f,0.026462166f,-0.014403205f,0.007205119f,
  -0.003175132f,0.001146649f,-0.000283292f,
};

/* chain A phase 2 (taps 3*h63[2::3]): the reverse of phase 0 by the filter's symmetry */
static const float HOSFIR_A64_P2[21]={
  -0.000283292f,0.001146649f,-0.003175132f,0.007205119f,-0.014403205f,0.026462166f,
  -0.046259213f,0.080259904f,-0.149975494f,0.407112747f,0.823801637f,-0.194222122f,
  0.097402886f,-0.055482779f,0.031997684f,-0.017775996f,0.009182924f,-0.004246241f,
  0.001657894f,-0.000481949f,0.000062395f,
};

/* chain B phase 0 (taps 2*h63[0::2]): zeros at j == 2 (mod 3); no center tap (31 is odd) */
static const float HOSFIR_B64_P0[32]={
  0.000041597f,-0.000188861f,0.0f,0.001105262f,-0.002116755f,0.0f,0.006121950f,
  -0.009602137f,0.0f,0.021331789f,-0.030839475f,0.0f,0.064935260f,-0.099983662f,0.0f,
  0.549201071f,0.549201071f,0.0f,-0.099983662f,0.064935260f,0.0f,-0.030839475f,
  0.021331789f,0.0f,-0.009602137f,0.006121950f,0.0f,-0.002116755f,0.001105262f,0.0f,
  -0.000188861f,0.000041597f,
};

/* chain B phase 1 (taps 2*h63[1::2]): zeros at j == 0 (mod 3) except the center tap j=15 */
static const float HOSFIR_B64_P1[31]={
  0.0f,-0.000321299f,0.000764433f,0.0f,-0.002830827f,0.004803413f,0.0f,
  -0.011850663f,0.017641444f,0.0f,-0.036988519f,0.053506605f,0.0f,-0.129481420f,
  0.271408498f,0.666684568f,0.271408498f,-0.129481420f,0.0f,0.053506605f,
  -0.036988519f,0.0f,0.017641444f,-0.011850663f,0.0f,0.004803413f,-0.002830827f,0.0f,
  0.000764433f,-0.000321299f,0.0f,
};

/* phase pointers and tap counts (chain A: the two nonzero phases; phase 1 is the scaled
 * delay HOSFIR_D*, no table. Chain B and the 2x up pair are N/2 per phase). */
#define HOSFIR_A32_PH {HOSFIR_A32_P0,HOSFIR_A32_P2}
#define HOSFIR_A64_PH {HOSFIR_A64_P0,HOSFIR_A64_P2}
#define HOSFIR_B32_PH {HOSFIR_B32_P0,HOSFIR_B32_P1}
#define HOSFIR_B64_PH {HOSFIR_B64_P0,HOSFIR_B64_P1}

/* OS variant selectors for horse_osfir(). */
#define HORSE_OSFIR_2X_16 0u    /* 96 kHz, halfband 15t: the cheap one (39500/47600 cyc) */
#define HORSE_OSFIR_2X_96 1u    /* 96 kHz, halfband 95t: the cleanest (47200/55300 cyc) */
#define HORSE_OSFIR_15X_32 2u   /* 72 kHz, odd N=33: cheapest (38200/44200 cyc) */
#define HORSE_OSFIR_15X_64 3u   /* 72 kHz, odd N=63: best clean/cost ratio (40900/46900) */

typedef struct FrostHorseOsFir{
  /* 2x halfband: 48k input history ring (depth 64 >= the 48-tap arm and the
   * 23-sample odd delay); the clipped 96k even/odd streams as rings (ue_r 64 >=
   * the 48-tap down arm, uo_r 32 >= the 24-sample down odd delay). Ring depths
   * are powers of two so the wrap is a mask; the write index points at the next
   * free slot, the newest sample at (w-1)&mask. */
  float in_r[64];unsigned in_w;
  float ue_r[64];unsigned ue_w;
  float uo_r[32];unsigned uo_w;
  /* 1.5x: chain A input ring 32 (>= the 21-tap phase), chain B ring 32 (= the
   * 32-tap phase). fifo evens out the 2,0,2,0 chain B output pattern. */
  float ua_r[32];unsigned ua_w;
  float ub_r[32];unsigned ub_w;
  float fifo[4];unsigned fr,fw;
  unsigned i_ctr,m_ctr;        /* 1.5x: 48k input parity, chain A output counter */
  unsigned i72_ctr,j_ctr;      /* 1.5x: 72k counter (chain B schedule), its outputs */
}FrostHorseOsFir;

static inline __attribute__((always_inline)) void horse_osfir_reset(FrostHorseOsFir *s)
{__builtin_memset(s,0,sizeof *s);}

/* Ring-buffer delay line: push writes the next free slot (mask wrap, no memmove);
 * hr_dot sums h[k] * newest-first history, same accumulation order as the old
 * shift-register dot (bit-identical output for the unchanged 1.5x math). */
static inline __attribute__((always_inline)) void hr_push(float *r,unsigned n,unsigned *w,float x)
{r[*w]=x;*w=(*w+1u)&(n-1u);}

/* Sums h[k] * r[(wn-1-k)&(n-1)] newest-first, same accumulation order as the indexed
 * form (bit-exact), as mask-free pointer walks: p starts at r[(wn-1)&(n-1)] and steps
 * down per tap. It crosses the ring start at step w0+1 exactly when w0 < len-1 (the
 * split s below); there the walk resumes at r[n-1]. No per-tap (wn-1-k)&(n-1u) indexing
 * -- the 2026-12-28 measurement showed the per-tap address arithmetic is the bottleneck,
 * not the MAC count (horse_os_fir.h cost model). */
static inline __attribute__((always_inline)) float hr_dot(const float *h,const float *r,unsigned n,unsigned wn,unsigned len)
{
  unsigned w0=(wn-1u)&(n-1u),s=w0+1u<len?w0+1u:len,k;
  const float *p=r+w0;float acc=0.0f;
  for(k=0;k<s;++k){acc+=h[k]**p;--p;}
  if(w0<len-1u)p=r+n-1u;
  for(k=s;k<len;++k){acc+=h[k]**p;--p;}
  return acc;
}

/* Zero-skipping dot for the odd-N 1.5x chain B phases: every 3rd tap at j == z (mod 3)
 * is an exact zero (the tables carry 0.0f there), so loop the two nonzero residue
 * classes -- the nonzero MACs, no wasted iterations on zeros. The center tap (odd N)
 * falls in the skipped class for 15X_32 B0 (j=8) and 15X_64 B1 (j=15): it is added as
 * its own scaled term (dc = 2*h[center], j0 its phase index; dc = 0 where the phase has
 * no center tap, which adds 0*x = 0 exactly). Verified bit-exact vs the all-unfolded
 * hr_dot on 400-sample random windows. */
static inline __attribute__((always_inline)) float hr_dot_z3(const float *h,const float *r,unsigned n,unsigned wn,unsigned len,unsigned z,float dc,unsigned j0)
{
  float s=0.0f;unsigned k,r0;
  for(r0=0;r0<3u;++r0){
    if(r0==z)continue;
    for(k=r0;k<len;k+=3u)s+=h[k]*r[(wn-1u-k)&(n-1u)];
  }
  return s+dc*r[(wn-1u-j0)&(n-1u)];
}

/* 2x halfband dirt path (48 -> 96 -> 48 kHz), one 48k sample in, one out.
 * v: 0 = HB15, 1 = HB95. aa: 0 = plain clippers, 1 = ADAA1 (drives.c passes 1).
 * Odd 96k outputs = 2*h[center]*x delayed (c-1)/2; even outputs = 2x the symmetric
 * arm convolution, pre-add folded (hp MACs + hp adds). The clippers run in the same
 * order as the plain designs (even, then odd). The decimator folds the clipped even
 * grid the same way and adds h[center]*u_odd delayed (c+1)/2. Ring depths 64/32
 * cover the 48-tap arm and the 23/24-sample delays.
 *
 * The arm walk is mode-specific, per the 2026-12-28 measurement: the deep arm (2X_96,
 * hp = 24) takes the split-pointer walk -- p descends from r[wn], q ascends from
 * r[(wn-M+1)&63], split at one wrap point computed per sample (p crosses the ring end
 * at step wn+1 when wn < hp-1, q at step M-1-wn when hp <= wn <= M-1, mutually
 * exclusive since M = 2*hp; neither when wn = hp-1 or wn >= M) -- measured -2.4 %;
 * the shallow arm (2X_16, hp = 4) keeps the indexed form, because the split setup
 * (the wrap computation, the two loop preambles, the pointer spills) outweighs the
 * 4-iteration loop -- measured +10 %. Both are bit-exact vs the indexed form (same
 * accumulation order; proved exhaustively on the host). hr_dot (the 1.5x chain A)
 * takes the split walk too, measured -5.1 / -7.5 %. */
static inline __attribute__((always_inline)) float horse_osfir2x(FrostHorseOsFir *s,float d,
                                                                  unsigned v,int aa,float *zs,float *zg)
{
  const float *a=v?HOSFIR_A95:HOSFIR_A15;
  const float c=v?HOSFIR_C95:HOSFIR_C15;
  unsigned hp=v?24u:4u,M=v?48u:8u,du=v?23u:3u,dd=v?24u:4u;
  float u0,u1,y;unsigned i,wn,we,wo,sp,wrap;
  const float *p,*q;
  hr_push(s->in_r,64u,&s->in_w,d);
  wn=(s->in_w-1u)&63u;
  u0=0.0f;
  if(v){
    p=s->in_r+wn;q=s->in_r+((wn+65u-M)&63u);
    if(wn<hp-1u){sp=wn+1u;wrap=1u;}
    else if(hp<=wn&&wn<=M-1u){sp=M-1u-wn;wrap=2u;}
    else{sp=hp;wrap=0u;}
    for(i=0;i<sp;++i){u0+=a[i]*(*p+*q);--p;++q;}
    if(wrap==1u){p=s->in_r+63u;q=s->in_r+((wn+65u-M+sp)&63u);}
    else if(wrap==2u){q=s->in_r;}
    for(i=sp;i<hp;++i){u0+=a[i]*(*p+*q);--p;++q;}
  }else{
    for(i=0;i<hp;++i)u0+=a[i]*(s->in_r[(wn-i)&63u]+s->in_r[(wn-M+1u+i)&63u]);
  }
  u0*=2.0f;                                  /* interpolation gain: 2*h -> unity in-band */
  u1=2.0f*c*s->in_r[(wn-du)&63u];            /* odd output: pure scaled delay */
  if(aa){u0=centaur_clip_aa(zs,zg,u0);u1=centaur_clip_aa(zs,zg,u1);}
  else{u0=centaur_clip(u0);u1=centaur_clip(u1);}
  hr_push(s->ue_r,64u,&s->ue_w,u0);
  hr_push(s->uo_r,32u,&s->uo_w,u1);
  we=(s->ue_w-1u)&63u;wo=(s->uo_w-1u)&31u;
  y=0.0f;
  if(v){
    p=s->ue_r+we;q=s->ue_r+((we+65u-M)&63u);
    if(we<hp-1u){sp=we+1u;wrap=1u;}
    else if(hp<=we&&we<=M-1u){sp=M-1u-we;wrap=2u;}
    else{sp=hp;wrap=0u;}
    for(i=0;i<sp;++i){y+=a[i]*(*p+*q);--p;++q;}
    if(wrap==1u){p=s->ue_r+63u;q=s->ue_r+((we+65u-M+sp)&63u);}
    else if(wrap==2u){q=s->ue_r;}
    for(i=sp;i<hp;++i){y+=a[i]*(*p+*q);--p;++q;}
  }else{
    for(i=0;i<hp;++i)y+=a[i]*(s->ue_r[(we-i)&63u]+s->ue_r[(we-M+1u+i)&63u]);
  }
  y+=c*s->uo_r[(wo-dd)&31u];                 /* decimator center tap on the odd grid */
  return y;
}

/* 1.5x dirt path (48 -> 72 -> 48 kHz), one 48k sample in, one out. Chain A (up3/down2,
 * filter 3*h) feeds the clippers, chain B (up2/down3, filter 2*h) decimates back.
 * v: 0 = FIR32 (odd N=33), 1 = FIR64 (odd N=63). Even inputs produce two 72k samples,
 * odd inputs one; chain B emits on 72k steps with (i72 mod 3) != 2, so a 4-float FIFO
 * evens the pattern out (the drain guard repeats the last output if the FIFO ever runs
 * empty). Odd N (2fc/fs = 1/3, center == 1 mod 3): chain A's phase 1 is a pure scaled
 * delay (one mul); phases 0/2 run plain hr_dot; chain B runs hr_dot_z3 (every-3rd zero
 * taps skipped, its center tap -- in the skipped class for 15X_32 B0 / 15X_64 B1 --
 * added as its own scaled term). Bit-exact vs the all-unfolded design. */
static inline __attribute__((always_inline)) float horse_osfir15x(FrostHorseOsFir *s,float d,
                                                                  unsigned v,int aa,float *zs,float *zg)
{
  static const float *const A32[2]=HOSFIR_A32_PH;static const float *const A64[2]=HOSFIR_A64_PH;
  static const float *const B32[2]=HOSFIR_B32_PH;static const float *const B64[2]=HOSFIR_B64_PH;
  static const unsigned B32Z[2]={2u,0u},B64Z[2]={2u,0u};       /* zero residues (same for both) */
  static const unsigned B32J[2]={8u,0u},B64J[2]={0u,15u};      /* center tap indices */
  static const unsigned B32L[2]={17u,16u},B64L[2]={32u,31u};   /* phase tap counts */
  static const float CB32[2]={HOSFIR_DB32,0.0f};               /* center taps: 15X_32 B0 */
  static const float CB64[2]={0.0f,HOSFIR_DB64};               /* 15X_64 B1 */
  const float *const *pa=v?A64:A32;const float *const *pb=v?B64:B32;
  const unsigned *bz=v?B64Z:B32Z,*bj=v?B64J:B32J,*bl=v?B64L:B32L;
  const float *cb=v?CB64:CB32;
  const float dc=v?HOSFIR_D64:HOSFIR_D32;         /* 3*h[center]: chain A phase 1 gain */
  const unsigned j0=v?10u:5u,al=v?21u:11u;        /* center's phase-1 index; chain A taps */
  unsigned par,o,p,q;float y,out;
  par=s->i_ctr++&1u;
  hr_push(s->ua_r,32u,&s->ua_w,d);
  for(o=0u;o<(par?1u:2u);++o){
    p=s->m_ctr++%3u;p=p==1u?2u:(p==2u?1u:0u);      /* phase (2m) mod 3 */
    if(p==1u)y=dc*s->ua_r[(s->ua_w-1u-j0)&31u];    /* center phase: pure scaled delay */
    else y=hr_dot(pa[p==2u?1u:0u],s->ua_r,32u,s->ua_w,al);
    y=aa?centaur_clip_aa(zs,zg,y):centaur_clip(y);
    hr_push(s->ub_r,32u,&s->ub_w,y);
    if(s->i72_ctr++%3u!=2u){                       /* chain B emits */
      q=s->j_ctr++&1u;
      s->fifo[s->fw++&3u]=hr_dot_z3(pb[q],s->ub_r,32u,s->ub_w,bl[q],bz[q],cb[q],bj[q]);
    }
  }
  if(s->fr!=s->fw)out=s->fifo[s->fr++&3u];
  else out=s->fifo[(s->fr-1u)&3u];                 /* drain guard */
  return out;
}

/* Dispatch: mode = HORSE_OSFIR_2X_16 / _2X_96 / _15X_32 / _15X_64. The branch is
 * constant over a block (the OS switch is stepped), so the compiler hoists it.
 * 2026-12-28: OS 8 (2X_96) moved to horse_allpass2x_aa below (the published HIIR allpass);
 * klon dispatches os 7 -> mode 0, os 9 -> mode 2, os 10 -> mode 3 here, os 8 -> allpass. */
static inline __attribute__((always_inline)) float horse_osfir(FrostHorseOsFir *s,float d,
                                                                unsigned mode,int aa,float *zs,float *zg)
{
  if(mode<=1u)return horse_osfir2x(s,d,mode,aa,zs,zg);
  return horse_osfir15x(s,d,mode-2u,aa,zs,zg);
}

/* 2026-12-28: the published Tonex HIIR allpass halfband (codec_hiir.h, order 6). The a0 chain
 * feeds the even output / odd input, the a1 chain the odd output / even input. Two mul + two add
 * per first-order allpass stage, NO history buffer -- oversampling without the ring-mask
 * per-tap bottleneck (the measured FIR bottleneck). Verified against the Tonex source. */
#define HOSFIR_AP_A0_0 0.0441819f
#define HOSFIR_AP_A0_1 0.3307442f
#define HOSFIR_AP_A0_2 0.7020529f
#define HOSFIR_AP_A1_0 0.1641889f
#define HOSFIR_AP_A1_1 0.5150869f
#define HOSFIR_AP_A1_2 0.8948896f
/* One first-order allpass stage: y = z + c*x; z = x - c*y. z = the state. */
static inline __attribute__((always_inline)) float hr_ap1(float *z,float c,float x)
{float y=*z+c*x;*z=x-c*y;return y;}
/* 2x allpass halfband (one s1 instance, z[0..5] = a0[0..2], a1[0..2]):
 * int(x) -> (y_even, y_odd); dec(x_even, x_odd) -> y = 0.5*(a0(x_odd) + a1(x_even)). */
static inline __attribute__((always_inline)) void hr_hiir_int(float *z,float x,float *ye,float *yo)
{
  float v0=x;
  v0=hr_ap1(z+0,HOSFIR_AP_A0_0,v0);v0=hr_ap1(z+1,HOSFIR_AP_A0_1,v0);v0=hr_ap1(z+2,HOSFIR_AP_A0_2,v0);
  float v1=x;
  v1=hr_ap1(z+3,HOSFIR_AP_A1_0,v1);v1=hr_ap1(z+4,HOSFIR_AP_A1_1,v1);v1=hr_ap1(z+5,HOSFIR_AP_A1_2,v1);
  *ye=v0;*yo=v1;
}
static inline __attribute__((always_inline)) float hr_hiir_dec(float *z,float xe,float xo)
{
  float v0=xo;
  v0=hr_ap1(z+0,HOSFIR_AP_A0_0,v0);v0=hr_ap1(z+1,HOSFIR_AP_A0_1,v0);v0=hr_ap1(z+2,HOSFIR_AP_A0_2,v0);
  float v1=xe;
  v1=hr_ap1(z+3,HOSFIR_AP_A1_0,v1);v1=hr_ap1(z+4,HOSFIR_AP_A1_1,v1);v1=hr_ap1(z+5,HOSFIR_AP_A1_2,v1);
  return 0.5f*(v0+v1);
}

/* 2x allpass dirt path (48 -> 96 -> 48), one 48k sample in, one out; ADAA1 clippers on both
 * substreams (carried state zs/zg, the clip order even-then-odd as in the plain designs).
 * z_up[0..5] = the up s1 allpass states, z_dn[0..5] = the down s1 states (the z[12..23] pack:
 * z_up = s->z+12, z_dn = s->z+18). Replaces the 2X_96 FIR mode (OS 8). */
static inline __attribute__((always_inline)) float horse_allpass2x_aa(float *z_up,float *z_dn,
                                                                      float d,float *zs,float *zg)
{
  float ye,yo;
  hr_hiir_int(z_up,d,&ye,&yo);
  ye=centaur_clip_aa(zs,zg,ye);yo=centaur_clip_aa(zs,zg,yo);
  return hr_hiir_dec(z_dn,ye,yo);
}

/* 4x allpass dirt path (48 -> 192 -> 48), one 48k sample in, one out; plain clippers
 * (centaur_clip, memoryless) on all four 192 kHz substreams, in order c2,e,f,h. The published
 * s2 lattice (hiir_s2_t, codec_hiir.h OSR 4: a0[2] = 0.0481486/0.4203417 even chain,
 * a1[2] = 0.1891165/0.7630743 odd chain) -- two s2 stages up (48->96, then 96->192 x2),
 * two s2 stages down (192->96 x2, then 96->48). s2 = the reduced-order (4 ap1) lattice the
 * Tonex header publishes for OSR 4; ~54 mul + 51 add per input, no history rings.
 * z_up[0..3] = stage 1, z_up[4..7]/[8..11] = stage 2 (streams a, b); z_dn likewise.
 * State = the workspace (in_r[0..11] up + ue_r[0..11] down). Replaces AA4 (OS 4) and A22 (OS 5).
 * No AA. */
#define HOSFIR_S2_A0_0 0.0481486f
#define HOSFIR_S2_A0_1 0.4203417f
#define HOSFIR_S2_A1_0 0.1891165f
#define HOSFIR_S2_A1_1 0.7630743f
/* One s2 stage: the reduced-order halfband lattice (2 ap1 per chain, 4 floats of state). */
static inline __attribute__((always_inline)) void hr_s2_int(float *z,float x,float *ye,float *yo)
{
  float v0=x;
  v0=hr_ap1(z+0,HOSFIR_S2_A0_0,v0);v0=hr_ap1(z+1,HOSFIR_S2_A0_1,v0);
  float v1=x;
  v1=hr_ap1(z+2,HOSFIR_S2_A1_0,v1);v1=hr_ap1(z+3,HOSFIR_S2_A1_1,v1);
  *ye=v0;*yo=v1;
}
static inline __attribute__((always_inline)) float hr_s2_dec(float *z,float xe,float xo)
{
  float v0=xo;
  v0=hr_ap1(z+0,HOSFIR_S2_A0_0,v0);v0=hr_ap1(z+1,HOSFIR_S2_A0_1,v0);
  float v1=xe;
  v1=hr_ap1(z+2,HOSFIR_S2_A1_0,v1);v1=hr_ap1(z+3,HOSFIR_S2_A1_1,v1);
  return 0.5f*(v0+v1);
}
static inline __attribute__((always_inline)) float horse_allpass4x(float *z_up,float *z_dn,float d)
{
  float a,b,c2,e,f,g,h,h2;
  hr_s2_int(z_up,d,&a,&b);             /* 48 -> 96 */
  hr_s2_int(z_up+4,a,&c2,&e);          /* 96 -> 192 (stream a) */
  hr_s2_int(z_up+8,b,&f,&h);           /* 96 -> 192 (stream b) */
  c2=centaur_clip(c2);e=centaur_clip(e);f=centaur_clip(f);h=centaur_clip(h);
  g=hr_s2_dec(z_dn,c2,e);              /* 192 -> 96 */
  h2=hr_s2_dec(z_dn+4,f,h);            /* 192 -> 96 */
  return hr_s2_dec(z_dn+8,g,h2);       /* 96 -> 48 */
}

/* ---- Generic AA dirt modes (2026-12-29): allpass_2x_AA / allpass_4x_AA on every
 * overdrive / distortion pedal (the AA switch appended to their parameters). The
 * published lattices above with the pedal's OWN ADAA1 clipper on the oversampled
 * substreams (even, then odd -- the clip order of the plain designs; the same
 * holder serves both substreams, as the stock ADAA1 does). The clip is a
 * float(*)(float*,float): frost_soft_clip_aa / frost_germanium_clip_aa /
 * frost_hard_clip_aa (each carries its previous-input state); the pointer is a
 * constant at every call site, so the inline below devirtualizes it. Sections
 * with a filter between clips run the filter at the OS rate too -- a one-pole at
 * the OS rate takes a96 = a48/(2-a48) (matched: w96 = w48/2), a constant expression
 * the compiler folds -- around hr_hiir_int / hr_hiir_dec (or hr_s2_int / hr_s2_dec).
 *
 * State: frost_aa2x takes 12 floats (z[0..5] up s1, z[6..11] down s1);
 * frost_aa4x takes 24 (z[0..11] up: stage 1 then the two 96->192 stages,
 * z[12..23] down). Kernels keep them where their own reset clears them: free
 * z[] slots (the drives), struct fields, or the modulation workspace
 * (FrostHorseOsFir, via an osfir pointer -- drives2 / bassdrv). */
#define FROST_AA_STOCK 0u   /* the pedal's original 48k path (the default: old presets keep their sound) */
#define FROST_AA_2X 1u      /* allpass_2x_AA: 48 -> 96 -> 48, the published s1 lattice, ADAA1 clippers */
#define FROST_AA_4X 2u      /* allpass_4x_AA: 48 -> 192 -> 48, the published s2 cascade, ADAA1 clippers */

static inline __attribute__((always_inline)) float frost_aa2x(float *z,float d,
                                                              float (*clip)(float *,float),float *zs)
{
  float ye,yo;
  hr_hiir_int(z,d,&ye,&yo);            /* 48 -> 96 */
  ye=clip(zs,ye);yo=clip(zs,yo);       /* ADAA1 on both substreams, even then odd */
  return hr_hiir_dec(z+6,ye,yo);       /* 96 -> 48 */
}

static inline __attribute__((always_inline)) float frost_aa4x(float *z,float d,
                                                              float (*clip)(float *,float),float *zs)
{
  float a,b,c2,e,f,g,h,h2;
  hr_s2_int(z,d,&a,&b);                /* 48 -> 96 */
  hr_s2_int(z+4,a,&c2,&e);             /* 96 -> 192 (stream a) */
  hr_s2_int(z+8,b,&f,&h);              /* 96 -> 192 (stream b) */
  c2=clip(zs,c2);e=clip(zs,e);f=clip(zs,f);h=clip(zs,h);   /* order c2, e, f, h (as horse_allpass4x) */
  g=hr_s2_dec(z+12,c2,e);              /* 192 -> 96 */
  h2=hr_s2_dec(z+16,f,h);              /* 192 -> 96 */
  return hr_s2_dec(z+20,g,h2);         /* 96 -> 48 */
}
#endif