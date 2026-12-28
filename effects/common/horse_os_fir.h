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
 * fold/alias/spectrogram re-measured in build/spectrograms/5_0/. The 1.5x pair keeps
 * its ring buffers too (mask instead of mod / memmove shifts, ~10-20k cycles/block of
 * real shift traffic saved); and its palindromic chain A phase (A32 phase 2, 10t;
 * A64 phase 0, 22t -- the filter's symmetry makes the stride-3 mirror map a phase to
 * its own reverse) folds by pre-add like the halfband arm (hr_dot_pal): half the muls
 * and half the loop iterations, the same response (rounding <= 8e-7 vs hr_dot, DC gain
 * kept). The other phases are reverse-pairs (A32 P1 = reverse P0, A64 P2 = reverse P1,
 * both chain B phases), whose dots share no work across phases -- left unfolded.
 *
 * The four variants (measured on the HORSE dirt path at gain 60, dirt signal after the
 * 4.5 kHz post-filter; alias = non-harmonic residue of 5/10/15/20 kHz tones, dB):
 *
 *   variant      rate    FIR        stopband (design)          fold  lat     cost_est_cycles
 *   OSFIR_2X_16  96 kHz  HB 15t     36k -34, 44k -104 dB      -48.7  0.15ms  39500 plain / 47600 AA
 *   OSFIR_2X_96  96 kHz  HB 95t     30k -97, 40k -143 dB      -46.8  0.98ms  47200 plain / 55300 AA
 *   OSFIR_15X_32 72 kHz  32t        36k -62, 48k -95 dB       -45.6  0.22ms  39140 plain / 45240 AA
 *   OSFIR_15X_64 72 kHz  64t        30k -64, 36k -101 dB      -45.6  0.44ms  43050 plain / 49150 AA
 *   with ADAA1 on both clippers the alias drops another ~8..24 dB (2X_96 dirt: -39/-36
 *   dB at 5/10 kHz) at the cost above. STOCK reference 34600 cycles. Use: 2X_96+AA = cleanest, 15X_64+AA
 *   = best clean/cost ratio, 2X_16 = the cheap one, 15X_32 = the cheapest of the four.
 *
 * In HORSE (effects/drives klon) these are the OS modes 12..15 (2X_16, 2X_96, 15X_32,
 * 15X_64), ADAA1 on. The state (FrostHorseOsFir) lives in the slot's modulation
 * workspace, reached through FrostDrive.osfir (set by frost_instance_init_workspace);
 * HORSE is a modulation-class effect so each instance owns one workspace object.
 *
 * Cost model (engine/load_costs.h convention, Cortex-M4, per 64-sample 48k block):
 *   base 28000 + FIR MACs x 2.0 cyc (M4 float) + adds x 1.0 (pre-add folds) +
 *   muls x 2.0 + clipper calls x (75 plain / 138 AA), clips = 128 (2x) / 96 (1.5x).
 *   2x halfband per sample: M MACs (M/2 up + M/2 down), M adds, 3 muls (up gain,
 *   odd up, decimator center) -- M = 8 (2X_16) / 48 (2X_96). The 1.5x MACs are
 *   unchanged except the palindromic phase, which folds to its half (chain A 1.5
 *   outputs x N/3 minus 0.5 outputs x the palindromic phase's half; ~-160 (15X_32) /
 *   ~-350 (15X_64) cycles/block, plus half the loop iterations on the M4); its
 *   ring-buffer shifts are real savings on top (not counted).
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

/* 1.5x (unchanged designs, fs 144 kHz): fixed generated tables (the generator script is not in
 * the repo; keep them byte-stable -- the parity tests compare renders bit for bit).
 * Chain A phases 11/11/10 (FIR32) and 22/21/21 (FIR64), chain B 16/16 and 32/32,
 * stored pre-decimated (stride 3 for chain A, stride 2 for chain B). The palindromic chain A
 * phase is stored as its FOLDED half (HOSFIR_A32_P2F / HOSFIR_A64_P0F, 2026-12-28) and run
 * through hr_dot_pal. */

/* 1.5x FIR32 (72 kHz, fs 144 kHz design): chain A phases 11/11/10 taps, chain B 16/16. */
/* chain A phase 0 (taps 3*h144[0::3]) */
static const float HOSFIR_A32_P0[11]={
  -0.000028169f,0.001269727f,-0.008590827f,0.033686229f,-0.109597023f,0.950751048f,
  0.170919406f,-0.050042277f,0.014112281f,-0.002633697f,0.000170277f,
};

/* chain A phase 1 (taps 3*h144[1::3]) */
static const float HOSFIR_A32_P1[11]={
  0.000170277f,-0.002633697f,0.014112281f,-0.050042277f,0.170919406f,0.950751048f,
  -0.109597023f,0.033686229f,-0.008590827f,0.001269727f,-0.000028169f,
};

/* chain A phase 2 -- FOLDED (2026-12-28): palindromic (h[k] = h[9-k]), so the dot folds by
 * pre-add (hr_dot_pal): a[k]*(x[k]+x[9-k]) over k < 5, half the muls, the same response
 * (rounding differs by <= 5e-7, like the 2x halfband fold). First half of the 10 taps. */
static const float HOSFIR_A32_P2F[5]={
  0.001055866f,-0.009875395f,0.044344246f,-0.147330158f,0.611788465f,
};

/* chain B phase 0 (taps 2*h144[0::2]) */
static const float HOSFIR_B32_P0[16]={
  -0.000018779f,0.000703911f,-0.001755798f,-0.005727218f,0.029562830f,-0.033361518f,
  -0.073064682f,0.407858977f,0.633834032f,0.113946270f,-0.098220105f,0.022457486f,
  0.009408187f,-0.006583596f,0.000846484f,0.000113518f,
};

/* chain B phase 1 (taps 2*h144[1::2]) */
static const float HOSFIR_B32_P1[16]={
  0.000113518f,0.000846484f,-0.006583596f,0.009408187f,0.022457486f,-0.098220105f,
  0.113946270f,0.633834032f,0.407858977f,-0.073064682f,-0.033361518f,0.029562830f,
  -0.005727218f,-0.001755798f,0.000703911f,-0.000018779f,
};

/* 1.5x FIR64 (72 kHz, fs 144 kHz design): chain A phases 22/21/21 taps, chain B 32/32. */
/* chain A phase 0 -- FOLDED (2026-12-28): palindromic (h[k] = h[63-k]), hr_dot_pal folds it
 * by pre-add: a[k]*(x[k]+x[63-k]) over k < 11, half the muls, the same response
 * (rounding differs by <= 8e-7, like the 2x halfband fold). First half of the 22 taps. */
static const float HOSFIR_A64_P0F[11]={
  0.000027721f,-0.000300011f,0.001203044f,-0.003429031f,0.008041663f,-0.016572938f,
  0.031279550f,-0.056034170f,0.099781149f,-0.194528469f,0.630528247f,
};

/* chain A phase 1 (taps 3*h144[1::3]) */
static const float HOSFIR_A64_P1[21]={
  0.000039030f,-0.000251801f,0.000876933f,-0.002318339f,0.005178851f,-0.010323048f,
  0.019069259f,-0.033878133f,0.061205068f,-0.129439461f,0.953918838f,0.185944784f,
  -0.076209715f,0.041021157f,-0.023147319f,0.012751991f,-0.006587280f,0.003077793f,
  -0.001241420f,0.000398083f,-0.000082025f,
};

/* chain A phase 2 (taps 3*h144[2::3]) */
static const float HOSFIR_A64_P2[21]={
  -0.000082025f,0.000398083f,-0.001241420f,0.003077793f,-0.006587280f,0.012751991f,
  -0.023147319f,0.041021157f,-0.076209715f,0.185944784f,0.953918838f,-0.129439461f,
  0.061205068f,-0.033878133f,0.019069259f,-0.010323048f,0.005178851f,-0.002318339f,
  0.000876933f,-0.000251801f,0.000039030f,
};

/* chain B phase 0 (taps 2*h144[0::2]) */
static const float HOSFIR_B64_P0[32]={
  0.000018481f,-0.000054684f,-0.000167868f,0.000802029f,-0.000827613f,-0.001545559f,
  0.005361108f,-0.004391520f,-0.006882032f,0.020853033f,-0.015431546f,-0.022585422f,
  0.066520766f,-0.050806477f,-0.086292974f,0.420352165f,0.635945892f,0.123963189f,
  -0.129685646f,0.040803379f,0.027347438f,-0.037356113f,0.012712839f,0.008501327f,
  -0.011048625f,0.003452567f,0.002051862f,-0.002286021f,0.000584622f,0.000265389f,
  -0.000200007f,0.000026020f,
};

/* chain B phase 1 (taps 2*h144[1::2]): phase1[i] = phase0[31-i] by the filter's
 * symmetry (h[k] = h[63-k]), i.e. the reverse of B64_P0 -- keep the order. */
static const float HOSFIR_B64_P1[32]={
  0.000026020f,-0.000200007f,0.000265389f,0.000584622f,-0.002286021f,0.002051862f,
  0.003452567f,-0.011048625f,0.008501327f,0.012712839f,-0.037356113f,0.027347438f,
  0.040803379f,-0.129685646f,0.123963189f,0.635945892f,0.420352165f,-0.086292974f,
  -0.050806477f,0.066520766f,-0.022585422f,-0.015431546f,0.020853033f,-0.006882032f,
  -0.004391520f,0.005361108f,-0.001545559f,-0.000827613f,0.000802029f,-0.000167868f,
  -0.000054684f,0.000018481f,
};

/* phase pointers and tap counts (chain A lengths are ceil((N-p)/3): 32t -> 11/11/10,
 * 64t -> 22/21/21; chain B and the 2x up pair are N/2 per phase). The palindromic chain A
 * phase (A32 phase 2, A64 phase 0) carries its FOLDED half table; HOSFIR_A*_FL flags it,
 * hr_dot_pal folds it by pre-add (2026-12-28). */
#define HOSFIR_A32_PH {HOSFIR_A32_P0,HOSFIR_A32_P1,HOSFIR_A32_P2F}
#define HOSFIR_A32_LN {11u,11u,10u}
#define HOSFIR_A32_FL {0u,0u,1u}
#define HOSFIR_A64_PH {HOSFIR_A64_P0F,HOSFIR_A64_P1,HOSFIR_A64_P2}
#define HOSFIR_A64_LN {22u,21u,21u}
#define HOSFIR_A64_FL {1u,0u,0u}
#define HOSFIR_B32_PH {HOSFIR_B32_P0,HOSFIR_B32_P1}
#define HOSFIR_B64_PH {HOSFIR_B64_P0,HOSFIR_B64_P1}

/* OS variant selectors for horse_osfir(). */
#define HORSE_OSFIR_2X_16 0u    /* 96 kHz, halfband 15t: the cheap one (39500/47600 cyc) */
#define HORSE_OSFIR_2X_96 1u    /* 96 kHz, halfband 95t: the cleanest (47200/55300 cyc) */
#define HORSE_OSFIR_15X_32 2u   /* 72 kHz, 32 taps: cheapest (39300/45400 cyc) */
#define HORSE_OSFIR_15X_64 3u   /* 72 kHz, 64 taps: best clean/cost ratio (43400/49500) */

typedef struct FrostHorseOsFir{
  /* 2x halfband: 48k input history ring (depth 64 >= the 48-tap arm and the
   * 23-sample odd delay); the clipped 96k even/odd streams as rings (ue_r 64 >=
   * the 48-tap down arm, uo_r 32 >= the 24-sample down odd delay). Ring depths
   * are powers of two so the wrap is a mask; the write index points at the next
   * free slot, the newest sample at (w-1)&mask. */
  float in_r[64];unsigned in_w;
  float ue_r[64];unsigned ue_w;
  float uo_r[32];unsigned uo_w;
  /* 1.5x: chain A input ring 32 (>= the 22-tap phase), chain B ring 32 (= the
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

static inline __attribute__((always_inline)) float hr_dot(const float *h,const float *r,unsigned n,unsigned wn,unsigned len)
{
  float s=0.0f;unsigned k;
  for(k=0;k<len;++k)s+=h[k]*r[(wn-1u-k)&(n-1u)];
  return s;
}

/* Folded dot for a PALINDROMIC phase (p[k] = p[len-1-k], even len): the pair (k, len-1-k)
 * shares one pre-add, s = sum a[k]*(x[k]+x[len-1-k]) over k < len/2 -- half the muls and
 * half the loop iterations, the same response (rounding differs by <= 8e-7, like the 2x
 * halfband fold; verified against hr_dot). a = the phase's first half. */
static inline __attribute__((always_inline)) float hr_dot_pal(const float *a,const float *r,unsigned n,unsigned wn,unsigned len)
{
  float s=0.0f;unsigned k,h=len>>1;
  for(k=0;k<h;++k)s+=a[k]*(r[(wn-1u-k)&(n-1u)]+r[(wn-len+k)&(n-1u)]);
  return s;
}

/* 2x halfband dirt path (48 -> 96 -> 48 kHz), one 48k sample in, one out.
 * v: 0 = HB15, 1 = HB95. aa: 0 = plain clippers, 1 = ADAA1 (drives.c passes 1).
 * Odd 96k outputs = 2*h[center]*x delayed (c-1)/2; even outputs = 2x the symmetric
 * arm convolution, pre-add folded (hp MACs + hp adds). The clippers run in the same
 * order as the plain designs (even, then odd). The decimator folds the clipped even
 * grid the same way and adds h[center]*u_odd delayed (c+1)/2. Ring depths 64/32
 * cover the 48-tap arm and the 23/24-sample delays. */
static inline __attribute__((always_inline)) float horse_osfir2x(FrostHorseOsFir *s,float d,
                                                                  unsigned v,int aa,float *zs,float *zg)
{
  const float *a=v?HOSFIR_A95:HOSFIR_A15;
  const float c=v?HOSFIR_C95:HOSFIR_C15;
  unsigned hp=v?24u:4u,M=v?48u:8u,du=v?23u:3u,dd=v?24u:4u;
  float u0,u1,y;unsigned i,wn,we,wo;
  hr_push(s->in_r,64u,&s->in_w,d);
  wn=(s->in_w-1u)&63u;
  u0=0.0f;
  for(i=0;i<hp;++i)u0+=a[i]*(s->in_r[(wn-i)&63u]+s->in_r[(wn-M+1u+i)&63u]);
  u0*=2.0f;                                  /* interpolation gain: 2*h -> unity in-band */
  u1=2.0f*c*s->in_r[(wn-du)&63u];            /* odd output: pure scaled delay */
  if(aa){u0=centaur_clip_aa(zs,zg,u0);u1=centaur_clip_aa(zs,zg,u1);}
  else{u0=centaur_clip(u0);u1=centaur_clip(u1);}
  hr_push(s->ue_r,64u,&s->ue_w,u0);
  hr_push(s->uo_r,32u,&s->uo_w,u1);
  we=(s->ue_w-1u)&63u;wo=(s->uo_w-1u)&31u;
  y=0.0f;
  for(i=0;i<hp;++i)y+=a[i]*(s->ue_r[(we-i)&63u]+s->ue_r[(we-M+1u+i)&63u]);
  y+=c*s->uo_r[(wo-dd)&31u];                 /* decimator center tap on the odd grid */
  return y;
}

/* 1.5x dirt path (48 -> 72 -> 48 kHz), one 48k sample in, one out. Chain A (up3/down2,
 * filter 3*h144) feeds the clippers, chain B (up2/down3, filter 2*h144) decimates back.
 * v: 0 = FIR32, 1 = FIR64. Even inputs produce two 72k samples, odd inputs one; chain B
 * emits on 72k steps with (i72 mod 3) != 2, so a 4-float FIFO evens the pattern out
 * (the drain guard repeats the last output if the FIFO ever runs empty). The palindromic
 * chain A phase (A32 phase 2, A64 phase 0) runs folded (hr_dot_pal, 2026-12-28): half the
 * muls and iterations, the same response (rounding <= 8e-7 vs hr_dot). */
static inline __attribute__((always_inline)) float horse_osfir15x(FrostHorseOsFir *s,float d,
                                                                   unsigned v,int aa,float *zs,float *zg)
{
  static const float *const A32[3]=HOSFIR_A32_PH;static const unsigned A32L[3]=HOSFIR_A32_LN;
  static const unsigned char A32F[3]=HOSFIR_A32_FL;
  static const float *const A64[3]=HOSFIR_A64_PH;static const unsigned A64L[3]=HOSFIR_A64_LN;
  static const unsigned char A64F[3]=HOSFIR_A64_FL;
  static const float *const B32[2]=HOSFIR_B32_PH;static const float *const B64[2]=HOSFIR_B64_PH;
  const float *const *pa=v?A64:A32;const unsigned *la=v?A64L:A32L;
  const unsigned char *fa=v?A64F:A32F;
  const float *const *pb=v?B64:B32;
  unsigned n=v?64u:32u,half=n>>1,par,o,p,q;float y,out;
  par=s->i_ctr++&1u;
  hr_push(s->ua_r,32u,&s->ua_w,d);
  for(o=0u;o<(par?1u:2u);++o){
    p=s->m_ctr++%3u;p=p==1u?2u:(p==2u?1u:0u);      /* phase (2m) mod 3 */
    y=fa[p]?hr_dot_pal(pa[p],s->ua_r,32u,s->ua_w,la[p]):hr_dot(pa[p],s->ua_r,32u,s->ua_w,la[p]);
    y=aa?centaur_clip_aa(zs,zg,y):centaur_clip(y);
    hr_push(s->ub_r,32u,&s->ub_w,y);
    if(s->i72_ctr++%3u!=2u){                       /* chain B emits */
      q=s->j_ctr++&1u;
      s->fifo[s->fw++&3u]=hr_dot(pb[q],s->ub_r,32u,s->ub_w,half);
    }
  }
  if(s->fr!=s->fw)out=s->fifo[s->fr++&3u];
  else out=s->fifo[(s->fr-1u)&3u];                 /* drain guard */
  return out;
}

/* Dispatch: mode = HORSE_OSFIR_2X_16 / _2X_96 / _15X_32 / _15X_64. The branch is
 * constant over a block (the OS switch is stepped), so the compiler hoists it. */
static inline __attribute__((always_inline)) float horse_osfir(FrostHorseOsFir *s,float d,
                                                                unsigned mode,int aa,float *zs,float *zg)
{
  if(mode<=1u)return horse_osfir2x(s,d,mode,aa,zs,zg);
  return horse_osfir15x(s,d,mode-2u,aa,zs,zg);
}
#endif