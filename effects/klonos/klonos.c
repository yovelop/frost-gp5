/* KLONOS: the Centaur's topology (see effects/drives/drives.c klon) with the dirt path oversampled
 * 2x or 3x instead of ADAA (see klonos.h). Values are normalized: 1.0 ~ a hot pickup peak. */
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

/* The Centaur's coefficient set (drives.c klon_coef), plus the oversampling rate:
 * OS (p[3]): 0 = 2X, 1 = 3X. n and inv are constants over a block. */
typedef struct {float drive,clean,dirty,tone,level;unsigned n;float inv;} FrostKlonOsCoef;
static inline __attribute__((always_inline)) void klonos_coef(FrostKlonOsCoef *c,const float *p)
{
    float t=p[0]*0.01f,tr=p[1]*0.01f;
    c->drive=1.0f+60.0f*t*t;c->clean=1.0f-0.8f*t;c->dirty=0.2f+0.8f*t;
    c->tone=(2.2f*tr-1.0f)*0.8f;c->level=frost_level(p[2]);
    c->n=p[3]>0.5f?3u:2u;c->inv=1.0f/(float)c->n;
}
/* One sample: the clean path and the tone shelf exactly as the Centaur model; the dirt path is
 * interpolated up to c->n times the rate, clipped with the plain clippers (soft silicon, then the
 * germanium diodes) at the high rate, and box-averaged back down. The linear interpolation between
 * base-rate samples softens the top octave of the clipped signal (the trade against ADAA). */
static inline __attribute__((always_inline)) float klonos_step(FrostKlonOs *s,float x,const FrostKlonOsCoef *c)
{
    float d,sum,hi,u,v,acc,prev,t;unsigned i;
    d=(x+1.5f*frost_hp(&s->z[0],x,frost_onepole(400.0f)))*c->drive;
    prev=s->z[7];s->z[7]=d;
    acc=0.0f;
    for(i=0;i<c->n;++i){
        t=c->inv*(float)(i+1);                    /* 1 at the last tap: u = d exactly there */
        u=prev*(1.0f-t)+d*t;
        v=6.0f*frost_soft_clip(u*(1.0f/6.0f));
        v=0.35f*frost_germanium_clip(v*(1.0f/0.35f))*2.2f;
        acc+=v;
    }
    d=acc*c->inv;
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