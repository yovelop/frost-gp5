#include "vintage_fuzz.h"
#include <string.h>
#include "../common/filters.h"
#include "../common/horse_os_fir.h"   /* the AA mode's lattice (hr_hiir_int / dec, 2026-12-29) */
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"

void frost_vintage_fuzz_reset(FrostVintageFuzz *s){memset(s,0,sizeof(*s));}
/* One call a block (2026-12-12): bias and knob values once, states in locals, and the two substeps'
 * germanium curves share one divide. The per-sample entry is a one-sample block (bit-identical). */
/* INSTR = BASS (effects/common/frost_bass.h): crossover, output low-pass, sign and loudness trim. */
#define FACE_XOVER 200.0f
#define FACE_LPF 5000.0f
#define FACE_SIGN (-1.0f)
#define FACE_TRIM 1.0f
static inline __attribute__((always_inline)) float face_step(float xi,float drive,float bias,float rest,float shift,float level,float *previous,float *lp,float *hp,float *aa,unsigned aam,float *aaos)
{
    const float u=0.5f*(xi+*previous)*drive+bias,v=xi*drive+bias,du=1.0f+frost_absf(u),dv=1.0f+frost_absf(v),r=1.0f/(du*dv);
    float y;
    /* AA (p[4], 2026-12-29): 0 STOCK, 1 allpass_2x_AA -- the WHOLE two-substep
     * clip section (clip -> lp -> clip) runs up the published s1 lattice at 96 kHz,
     * ADAA1 on both substreams (even, then odd), back down; the lp state is shared,
     * sequentially, as everywhere in the AA modes. The lattice input is the section's
     * input xi; the coupling r is recomputed per substream from its own u and v.
     * The lattice state is s->aa_os; the ADAA1 holder stays the stock clipper state
     * aa, at the running rate. */
    if(aam){
        float ye,yo,ue,ve,due,dve,re;
        hr_hiir_int(aaos,xi,&ye,&yo);
        ue=0.5f*(ye+*previous)*drive+bias;ve=ye*drive+bias;
        due=1.0f+frost_absf(ue);dve=1.0f+frost_absf(ve);re=1.0f/(due*dve);
        ye=frost_germanium_clip_aa(aa,ue*dve*re*3.0f-shift)+rest;
        *lp+=0.38f*(ye-*lp);
        ye=frost_germanium_clip_aa(aa,ve*due*re*3.0f-shift)+rest;
        *lp+=0.38f*(ye-*lp);
        ue=0.5f*(yo+*previous)*drive+bias;ve=yo*drive+bias;
        due=1.0f+frost_absf(ue);dve=1.0f+frost_absf(ve);re=1.0f/(due*dve);
        yo=frost_germanium_clip_aa(aa,ue*dve*re*3.0f-shift)+rest;
        *lp+=0.38f*(yo-*lp);
        yo=frost_germanium_clip_aa(aa,ve*due*re*3.0f-shift)+rest;
        *lp+=0.38f*(yo-*lp);
        y=hr_hiir_dec(aaos+6,ye,yo);
    }else{
        y=frost_germanium_clip_aa(aa,u*dv*r*3.0f-shift)+rest;   /* 32d: ADAA1, output curve */
        *lp+=0.38f*(y-*lp);
        y=frost_germanium_clip_aa(aa,v*du*r*3.0f-shift)+rest;
        *lp+=0.38f*(y-*lp);
    }
    *previous=xi;return frost_hp(hp,*lp,frost_onepole(30.0f))*level;
}
FROST_HOT FROST_NOINLINE FROST_OVL(vintage_fuzz) void frost_vintage_fuzz_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostVintageFuzz *s=(FrostVintageFuzz *)state;
    const float drive=1.0f+0.9f*p[0],bias=0.05f+0.003f*p[2],rest=frost_germanium_clip(bias),level=frost_level(p[1]),shift=3.0f*rest+bias;
    float previous=s->previous,lp=s->lp,hp=s->hp,aa=s->aa[0];
    unsigned aam=(unsigned)(p[4]+0.5f);if(aam>1u)aam=1u;   /* AA (p[4]): read here, a change takes effect on the next block */
    (void)p_start;
    /* Two substeps through cascaded asymmetric germanium curves. Input-level
     * dependent saturation gives guitar-volume cleanup; no fake digital gate. */
    FROST_BASS_LOOP(frost_bass_on(p[3]),&s->bass.lp,&s->bass.sub,&s->bass.aux,x,out,n,FACE_XOVER,20.0f,FACE_LPF,level,FACE_SIGN,FACE_TRIM,face_step(h_,drive,bias,rest,shift,level,&previous,&lp,&hp,&aa,aam,s->aa_os));
    s->previous=previous;s->lp=lp;s->hp=hp;s->aa[0]=aa;
}
FROST_NOINLINE FROST_OVL(vintage_fuzz) float frost_vintage_fuzz_sample(FrostVintageFuzz *s,float x,const float *p)
{float y;frost_vintage_fuzz_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
