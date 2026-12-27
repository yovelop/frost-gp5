/* KLONOS: the Centaur's topology (see effects/drives/drives.c klon) with the dirt path run above the
 * sample rate (see klonos.h and effects/common/centaur_os.h). OS picks the anti-aliasing: 2X/3X
 * interpolate up and box-average down with the plain clippers; HB uses a halfband IIR pair at 2x and
 * HB4X cascades it at 4x; HB+AA adds ADAA1 to the HB clippers; AA2/AA3/AA4 clip with ADAA1 ("fast
 * ADAA2") at N-times interpolation; A2t clips at the sample rate with ADAA2 true; A22 uses 2x
 * interpolation with ADAA2 true; A3f uses 3x interpolation with fast ADAA3; x2f uses 2x
 * polyphase 8-tap FIR interpolation with plain clippers; pw4 adds fast ADAA4 (the four-sample
 * window) -- the cleanest oversampled path. Values are normalized:
 * 1.0 ~ a hot pickup peak. */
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

/* The Centaur's coefficient set (drives.c klon_coef), plus the dirt path selector:
 * OS (p[3]): 0 = 2X, 1 = 3X, 2 = HB, 3 = HB4X, 4 = HB+AA, 5 = AA2, 6 = AA3, 7 = AA4,
 * 8 = A2t, 9 = A22, 10 = A3f, 11 = x2f, 12 = pw4. n is the oversampling rate for the interpolation modes (and 1 for
 * A2t, which does not interpolate); inv = 1/n. n and inv are constants over a block. */
typedef struct {float drive,clean,dirty,tone,level;unsigned n;float inv;unsigned os;} FrostKlonOsCoef;
static inline __attribute__((always_inline)) void klonos_coef(FrostKlonOsCoef *c,const float *p)
{
    float t=p[0]*0.01f,tr=p[1]*0.01f;
    c->drive=1.0f+60.0f*t*t;c->clean=1.0f-0.8f*t;c->dirty=0.2f+0.8f*t;
    c->tone=(2.2f*tr-1.0f)*0.8f;c->level=frost_level(p[2]);
    unsigned os=(unsigned)(p[3]+0.5f);if(os>12u)os=12u;   /* the OS switch is stepped 0..12 */
    c->os=os;
    unsigned n=1u;
    if(os==0u||os==5u||os==9u||os==11u||os==12u)n=2u;
    else if(os==1u||os==6u||os==10u)n=3u;
    else if(os==7u)n=4u;
    c->n=n;c->inv=1.0f/(float)n;
}
/* One sample: the clean path and the tone shelf exactly as the Centaur model; the dirt path runs above
 * the sample rate per c->os (see centaur_os.h). The OS branch is constant over a block, so the
 * compiler hoists it. */
static inline __attribute__((always_inline)) float klonos_step(FrostKlonOs *s,float x,const FrostKlonOsCoef *c)
{
    float d,sum,hi,u,v,acc,prev,t;unsigned i;
    d=(x+1.5f*frost_hp(&s->z[0],x,frost_onepole(400.0f)))*c->drive;
    if(c->os==2u||c->os==4u){
        /* HB / HB+AA: zero-stuff up through the halfband filter (u = the real sample, v = the
         * interpolated one), clip at 96 kHz, halfband-filter back down and average (decimate).
         * The halfband up-filter has DC gain 1, so zero-stuff + filter halves the baseband; x2
         * restores the level so the clipper sees the full drive (as 2X does) and the loudness matches. */
        u=2.0f*centaur_hb(&s->z[8],d);
        v=2.0f*centaur_hb(&s->z[8],0.0f);
        if(c->os==4u){u=centaur_clip_aa(&s->z[14],&s->z[15],u);v=centaur_clip_aa(&s->z[14],&s->z[15],v);}
        else{u=centaur_clip(u);v=centaur_clip(v);}
        u=centaur_hb(&s->z[11],u);
        v=centaur_hb(&s->z[11],v);
        d=0.5f*(u+v);
    }else if(c->os==3u){
        /* HB4X: the halfband pair cascaded at 4x. Up 48->96 (stage 1) and 96->192 (stage 2), clip
         * the four substeps at 192 kHz, then down 192->96 (stage 1) and 96->48 (stage 2), each
         * stage filtering both substeps and averaging them (box-average decimation). Each up-stage's
         * halfband halves the baseband (DC gain 1); x2 after each stage restores the level so the
         * clipper sees the full drive and the loudness matches. */
        float a0=2.0f*centaur_hb(&s->z[16],d),a1=2.0f*centaur_hb(&s->z[16],0.0f);
        float b0=2.0f*centaur_hb(&s->z[19],a0),b1=2.0f*centaur_hb(&s->z[19],0.0f);
        float b2=2.0f*centaur_hb(&s->z[19],a1),b3=2.0f*centaur_hb(&s->z[19],0.0f);
        b0=centaur_clip(b0);b1=centaur_clip(b1);b2=centaur_clip(b2);b3=centaur_clip(b3);
        float c0=centaur_hb(&s->z[22],b0),c1=centaur_hb(&s->z[22],b1);
        float c2=centaur_hb(&s->z[22],b2),c3=centaur_hb(&s->z[22],b3);
        float e0=0.5f*(c0+c1),e1=0.5f*(c2+c3);
        float f0=centaur_hb(&s->z[25],e0),f1=centaur_hb(&s->z[25],e1);
        d=0.5f*(f0+f1);
    }else if(c->os==5u||c->os==6u||c->os==7u){
        /* AA2 / AA3 / AA4: the cheap N-times linear interpolation, clipped with ADAA1. */
        prev=s->z[7];s->z[7]=d;
        acc=0.0f;
        for(i=0;i<c->n;++i){
            t=c->inv*(float)(i+1);                    /* 1 at the last tap: u = d exactly there */
            u=prev*(1.0f-t)+d*t;
            u=centaur_clip_aa(&s->z[14],&s->z[15],u);
            acc+=u;
        }
        d=acc*c->inv;
    }else if(c->os==8u){
        /* A2t: no interpolation; ADAA2 true (cubic-knee segment mean) on both clippers. */
        d=centaur_clip_adaa2(&s->z[28],&s->z[29],d);
    }else if(c->os==9u){
        /* A22: 2x linear interpolation with ADAA2 true on both clippers. */
        prev=s->z[7];s->z[7]=d;
        acc=0.0f;
        for(i=0;i<2u;++i){
            t=0.5f*(float)(i+1);
            u=prev*(1.0f-t)+d*t;
            u=centaur_clip_adaa2(&s->z[28],&s->z[29],u);
            acc+=u;
        }
        d=acc*0.5f;
    }else if(c->os==10u){
        /* A3f: 3x linear interpolation with fast ADAA3 (the soft clip of the three-sample mean). */
        prev=s->z[7];s->z[7]=d;
        acc=0.0f;
        for(i=0;i<3u;++i){
            t=(1.0f/3.0f)*(float)(i+1);
            u=prev*(1.0f-t)+d*t;
            u=centaur_clip_aa3(&s->z[30],&s->z[32],u);
            acc+=u;
        }
        d=acc*(1.0f/3.0f);
    }else if(c->os==11u){
        /* x2f: 2x polyphase 8-tap FIR interpolation (proper image rejection, r8brain-class),
         * plain clippers at 96 kHz, box-average decimation. The FIR-only variant: no ADAA window. */
        u=centaur_fir8(&s->z[16],d);          /* 96 kHz substep 0: the real sample, filtered up */
        v=centaur_fir8(&s->z[16],0.0f);       /* 96 kHz substep 1: the zero-stuffed */
        u=centaur_clip(u);v=centaur_clip(v);
        d=0.5f*(u+v);
    }else if(c->os==12u){
        /* pw4: 2x polyphase 8-tap FIR interpolation with fast ADAA4 (the soft clip of the
         * four-sample moving average) on both clippers at 96 kHz, box-average decimation.
         * The wide window suppresses the 3rd harmonic (below 96 kHz Nyquist) -- the cleanest
         * oversampled path on the fold metric. */
        u=centaur_fir8(&s->z[16],d);
        v=centaur_fir8(&s->z[16],0.0f);
        u=centaur_clip_w4(&s->z[28],&s->z[31],u);
        v=centaur_clip_w4(&s->z[28],&s->z[31],v);
        d=0.5f*(u+v);
    }else{
        /* 2X / 3X: linear interpolation up, plain clippers at the high rate, box-average down. */
        prev=s->z[7];s->z[7]=d;
        acc=0.0f;
        for(i=0;i<c->n;++i){
            t=c->inv*(float)(i+1);                    /* 1 at the last tap: u = d exactly there */
            u=prev*(1.0f-t)+d*t;
            u=centaur_clip(u);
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