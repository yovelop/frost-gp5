/* KLONOS: the Centaur's topology (see effects/drives/drives.c klon) with the dirt path run above the
 * sample rate (see klonos.h). OS picks the anti-aliasing: 2X/3X interpolate up and box-average down
 * with the plain clippers; HB uses a halfband IIR pair at 2x; HB+AA adds ADAA1 to the HB clippers;
 * AA2 keeps the cheap 2x interpolation but clips with ADAA1. Values are normalized: 1.0 ~ a hot pickup peak. */
#include "klonos.h"
#include <stddef.h>
#include "../common/frost_bass.h"
#include "../../engine/hot_code.h"

void frost_klonos_reset(FrostKlonOs *s){__builtin_memset(s,0,sizeof *s);}
static float klonos_out(float y){return frost_rail(y,8.0f);}
/* INSTR = BASS voicing (effects/common/frost_bass.h): the same crossover, sign and trim as the
 * Centaur model, so the two voicings stay at the same loudness. */
#define KLONOS_XOVER 160.0f
#define KLONOS_SIGN (-1.0f)
#define KLONOS_TRIM 1.0f

/* The halfband low-pass for the HB dirt path (3rd-order elliptic, cutoff pi/2 at 96 kHz): keeps
 * 0..24 kHz flat (-0.1 dB at the transition), -18 dB at 36 kHz, -60 dB at 45.6 kHz; poles 0.689 and
 * 0.011 (stable). Transposed DF-II, three state floats; a[0] = 1. Used both to upsample (zero-stuff,
 * then filter: proper image rejection) and to downsample (anti-alias before decimation). */
#define KLONOS_HB_B0 0.23203f
#define KLONOS_HB_B1 0.68371f
#define KLONOS_HB_B2 0.68371f
#define KLONOS_HB_B3 0.23203f
#define KLONOS_HB_A1 0.36577f
#define KLONOS_HB_A2 0.47099f
#define KLONOS_HB_A3 (-0.00529f)
static inline __attribute__((always_inline)) float klonos_hb(float *z,float x)
{
    float y=KLONOS_HB_B0*x+z[0];
    z[0]=KLONOS_HB_B1*x-KLONOS_HB_A1*y+z[1];
    z[1]=KLONOS_HB_B2*x-KLONOS_HB_A2*y+z[2];
    z[2]=KLONOS_HB_B3*x-KLONOS_HB_A3*y;
    return y;
}
/* The Centaur's two clipper stages (soft silicon then germanium diodes), as in drives.c klon. Plain
 * (the 2X/3X/HB dirt paths) or with ADAA1 (HB+AA, AA2): the antiderivative clips the segment mean
 * between consecutive inputs, cutting fold-back at the cost of state and a gentle top-octave roll-off. */
static inline __attribute__((always_inline)) float klonos_clip(float u)
{
    float v=6.0f*frost_soft_clip(u*(1.0f/6.0f));
    return 0.35f*frost_germanium_clip(v*(1.0f/0.35f))*2.2f;
}
static inline __attribute__((always_inline)) float klonos_clip_aa(float *zs,float *zg,float u)
{
    float v=6.0f*frost_soft_clip_aa(zs,u*(1.0f/6.0f));
    return 0.35f*frost_germanium_clip_aa(zg,v*(1.0f/0.35f))*2.2f;
}

/* The Centaur's coefficient set (drives.c klon_coef), plus the dirt path selector:
 * OS (p[3]): 0 = 2X, 1 = 3X, 2 = HB, 3 = HB+AA, 4 = AA2. n and inv are constants over a block. */
typedef struct {float drive,clean,dirty,tone,level;unsigned n;float inv;unsigned os;} FrostKlonOsCoef;
static inline __attribute__((always_inline)) void klonos_coef(FrostKlonOsCoef *c,const float *p)
{
    float t=p[0]*0.01f,tr=p[1]*0.01f;
    c->drive=1.0f+60.0f*t*t;c->clean=1.0f-0.8f*t;c->dirty=0.2f+0.8f*t;
    c->tone=(2.2f*tr-1.0f)*0.8f;c->level=frost_level(p[2]);
    unsigned os=(unsigned)(p[3]+0.5f);if(os>4u)os=4u;   /* the OS switch is stepped 0..4 */
    c->os=os;
    c->n=(os==1u)?3u:2u;c->inv=1.0f/(float)c->n;   /* n is the oversampling rate for 2X/3X */
}
/* One sample: the clean path and the tone shelf exactly as the Centaur model; the dirt path runs above
 * the sample rate per c->os. The 2X/3X paths linearly interpolate up and box-average down (the
 * interpolation softens the top octave); the HB paths use the halfband pair (proper image rejection);
 * HB+AA and AA2 clip with ADAA1. The OS branch is constant over a block, so the compiler hoists it. */
static inline __attribute__((always_inline)) float klonos_step(FrostKlonOs *s,float x,const FrostKlonOsCoef *c)
{
    float d,sum,hi,u,v,acc,prev,t;unsigned i;
    d=(x+1.5f*frost_hp(&s->z[0],x,frost_onepole(400.0f)))*c->drive;
    if(c->os==2u||c->os==3u){
        /* HB / HB+AA: zero-stuff up through the halfband filter (u = the real sample, v = the
         * interpolated one), clip at 96 kHz, halfband-filter back down and average (decimate). */
        u=klonos_hb(&s->z[8],d);
        v=klonos_hb(&s->z[8],0.0f);
        if(c->os==3u){u=klonos_clip_aa(&s->z[14],&s->z[15],u);v=klonos_clip_aa(&s->z[14],&s->z[15],v);}
        else{u=klonos_clip(u);v=klonos_clip(v);}
        u=klonos_hb(&s->z[11],u);
        v=klonos_hb(&s->z[11],v);
        d=0.5f*(u+v);
    }else if(c->os==4u){
        /* AA2: the cheap 2x linear interpolation, but clipped with ADAA1. */
        prev=s->z[7];s->z[7]=d;
        acc=0.0f;
        for(i=0;i<2u;++i){
            t=0.5f*(float)(i+1);                    /* 1 at the last tap: u = d exactly there */
            u=prev*(1.0f-t)+d*t;
            u=klonos_clip_aa(&s->z[14],&s->z[15],u);
            acc+=u;
        }
        d=acc*0.5f;
    }else{
        /* 2X / 3X: linear interpolation up, plain clippers at the high rate, box-average down. */
        prev=s->z[7];s->z[7]=d;
        acc=0.0f;
        for(i=0;i<c->n;++i){
            t=c->inv*(float)(i+1);                    /* 1 at the last tap: u = d exactly there */
            u=prev*(1.0f-t)+d*t;
            u=klonos_clip(u);
            acc+=u;
        }
        d=acc*c->inv;
    }
    d=frost_lp(&s->z[1],d,frost_onepole(4500.0f));
    sum=x*c->clean+d*c->dirty;
    hi=sum-frost_lp(&s->z[2],sum,frost_onepole(1200.0f));sum+=c->tone*hi;
    sum=frost_hp(&s->z[3],sum,frost_onepole(20.0f));
    return klonos_out(sum*c->level);
}
FROST_HOT FROST_NOINLINE void frost_klonos_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start)
{
    FrostKlonOs *s=(FrostKlonOs *)state;FrostKlonOsCoef c;(void)p_start;klonos_coef(&c,p);
    {float lg=c.level;FROST_BASS_LOOP(frost_bass_on(p[4]),&s->z[4],&s->z[5],&s->z[6],x,y,n,KLONOS_XOVER,20.0f,0.0f,lg,KLONOS_SIGN,KLONOS_TRIM,klonos_step(s,h_,&c));}
}
FROST_HOT FROST_NOINLINE float frost_klonos_sample(FrostKlonOs *s,float x,const float *p)
{float y;frost_klonos_block(s,&x,&y,1u,p,0);return y;}   /* INSTR: one copy of the step (bit-identical to the block entry) */