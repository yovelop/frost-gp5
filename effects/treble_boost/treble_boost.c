#include "treble_boost.h"
#include <string.h>
#include "../common/filters.h"
#include "../common/horse_os_fir.h"   /* the AA mode's lattice (frost_aa2x / frost_aa4x, 2026-12-29) */
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

void frost_treble_boost_reset(FrostTrebleBoost *s){memset(s,0,sizeof(*s));}
/* 2026-12-24: a block entry, the knob-derived values (and their divides) once a block, the state in locals; the sample
 * entry is a one-sample block. Same arithmetic per sample, the same samples bit for bit.
 * AA (p[3], 2026-12-29): 0 STOCK, 1 allpass_2x_AA, 2 allpass_4x_AA -- RANGER's DSP
 * share is under 6.5 %, so it gets the dearer 4x too (the published s2 cascade
 * 48 -> 192 -> 48, ADAA1 on all four 192 kHz substreams, even then odd). The
 * germanium clipper is stateless here; in the AA modes it runs its ADAA1 variant
 * (frost_germanium_clip_aa) with the carried state s->gz[0], as everywhere else in
 * the AA modes. The lattice state is s->aa (2x: aa[0..11], 4x: aa[0..23]); the
 * rest subtraction joins at 48 kHz after the decimator (linear). */
FROST_NOINLINE FROST_OVL(treble_boost) void frost_treble_boost_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostTrebleBoost *s=(FrostTrebleBoost *)state;unsigned i;
    const float cutoff=350.0f+5.5f*p[1],drive=1.0f+0.35f*p[0],bias=0.15f,a=frost_onepole(cutoff),rest=frost_germanium_clip(bias),level=frost_level(p[2]);
    float hp=s->hp,dc=s->dc,lp=s->lp;
    unsigned aa=(unsigned)(p[3]+0.5f);if(aa>2u)aa=2u;   /* AA (p[3]): read here, a change takes effect on the next block */
    (void)p_start;
    for(i=0;i<n;++i){
        float y=frost_hp(&hp,x[i],a),d=drive*y+bias;
        if(aa==1u)d=frost_aa2x(s->aa,d,frost_germanium_clip_aa,s->gz);
        else if(aa==2u)d=frost_aa4x(s->aa,d,frost_germanium_clip_aa,s->gz);
        else d=frost_germanium_clip(d);
        y=d-rest;
        y=frost_hp(&dc,y,frost_onepole(25.0f));
        y=frost_lp(&lp,y,frost_onepole(12000.0f));
        out[i]=y*level;
    }
    s->hp=hp;s->dc=dc;s->lp=lp;
}
FROST_NOINLINE FROST_OVL(treble_boost) float frost_treble_boost_sample(FrostTrebleBoost *s,float x,const float *p)
{float y;frost_treble_boost_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
