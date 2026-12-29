#include "overdrive.h"
#include "../common/frost_dsp.h"   /* frost_hard_clip_aa (the AA mode's clipper, 2026-12-29) */
#include "../common/horse_os_fir.h"   /* the AA mode's lattices (hr_hiir / hr_s2, 2026-12-29) */
#include "../../engine/hot_code.h"
void frost_overdrive_reset(FrostOverdrive *s)
{ s->previous=s->highpass=s->tone=0.0f; __builtin_memset(s->aa,0,sizeof s->aa); __builtin_memset(s->hz,0,sizeof s->hz); }
FROST_HOT float frost_overdrive_sample(FrostOverdrive *s,float input,const float *p)
{
    float driven,shaped,a;
    /* AA (p[3], 2026-12-29): 0 STOCK, 1 allpass_2x_AA, 2 allpass_4x_AA -- DRIVE's
     * DSP share is under 6.5 %, so it gets the dearer 4x too. The cubic IS
     * frost_hard_clip (the rails and the odd cubic with zero slope at +/-1); the
     * AA modes run its ADAA1 variant on the lattice's substreams (even, then odd).
     * The lattice state is s->aa (2x: aa[0..11], 4x: aa[0..23]), the ADAA1 holder
     * s->hz. */
    unsigned aam=(unsigned)(p[3]+0.5f);if(aam>2u)aam=2u;
    /* Fixed DC blocker before the nonlinearity; no parameter-dependent design
     * or transcendental functions in the sample loop. */
    s->highpass=input-s->previous+0.995f*s->highpass;s->previous=input;
    driven=s->highpass*p[0];
    /* Odd C1 cubic joins the constant rails with zero slope at +/-1.
     * Native-rate processing is NOT alias-free; see README quality policy. */
    if(aam==1u){
        float ye,yo;
        hr_hiir_int(s->aa,driven,&ye,&yo);
        ye=frost_hard_clip_aa(s->hz,ye);
        yo=frost_hard_clip_aa(s->hz,yo);
        shaped=hr_hiir_dec(s->aa+6,ye,yo);
    }else if(aam==2u){
        float a1,b1,c2,e,f,g,h,h2;
        hr_s2_int(s->aa,driven,&a1,&b1);         /* 48 -> 96 */
        hr_s2_int(s->aa+4,a1,&c2,&e);            /* 96 -> 192 (stream a) */
        hr_s2_int(s->aa+8,b1,&f,&h);             /* 96 -> 192 (stream b) */
        c2=frost_hard_clip_aa(s->hz,c2);e=frost_hard_clip_aa(s->hz,e);
        f=frost_hard_clip_aa(s->hz,f);h=frost_hard_clip_aa(s->hz,h);
        g=hr_s2_dec(s->aa+12,c2,e);              /* 192 -> 96 */
        h2=hr_s2_dec(s->aa+16,f,h);              /* 192 -> 96 */
        shaped=hr_s2_dec(s->aa+20,g,h2);         /* 96 -> 48 */
    }else{
        if(driven>=1.0f)shaped=1.0f;
        else if(driven<=-1.0f)shaped=-1.0f;
        else shaped=driven*(1.5f-0.5f*driven*driven);
    }
    a=0.03f+0.47f*p[1]*p[1];
    s->tone+=a*(shaped-s->tone);
    return s->tone*p[2];
}
