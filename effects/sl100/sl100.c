#include "sl100.h"
#include <string.h>
#include "../common/filters.h"
#include "../common/horse_os_fir.h"   /* the AA mode's allpass lattice (hr_hiir_int / hr_hiir_dec, 2026-12-29) */
#include "../common/amp_clip.h"
#include "../../engine/hot_code.h"
/* SL-100 (beta.14): original behavioral voicing inspired by the Soldano
 * SLO-100's three channels, built like the Frost amp heads (effects/amp_heads):
 * 2x oversampled asymmetric triode-like stages, a loaded three-band tone stack
 * after the preamp, a sagging EL34-style power stage with PRESENCE and a fixed
 * low resonance (DEPTH, voiced per channel), two-pole decimation and DC block.
 *
 *  CLEAN   one stage, low drive, open and glassy, little low resonance.
 *  CRUNCH  two cascaded stages, mid-forward, medium resonance.
 *  LEAD    three cascaded stages with a cold-biased (asymmetric) clipper, a
 *          tighter input (second pre-clip high-pass), ~2.5 kHz pre-clip
 *          low-passes per stage (Miller roll-off) and full resonance.
 *  BRT     (CLEAN BRT, CRUNCH BRT) the bright cap across the gain control:
 *          a treble lift ahead of the first stage that fades out as GAIN
 *          rises, like the real cap. LEAD has none.
 *
 * Changing MODE re-voices the stages without clearing their histories (a
 * channel switch, not a reset). Coefficients below are one-pole constants at
 * the 2x rate (frost_onepole(f/2)) unless noted; the tables live with the code.
 * Trims: at the defaults (LEVEL 70) LEAD and CRUNCH match UK-800 at its
 * defaults and CLEAN sits ~2 dB below (host chord, tests/test_sl100.py).
 * Not a measured match, manufacturer implementation or endorsement. */
typedef struct {
    float in,inter,drive,stage,power,bias,sag,mids,lowc,highc,pres,depth,trim;
    unsigned stages;
} Sl100Voice;
static const Sl100Voice sl100_voice[3]={
    /* in(30)      inter(45)    drive stage power bias  sag   mids  low(160)     high(1000)   pres depth trim */
    {0.00195964765f,0.00293659413f,  5.0f,1.0f,1.6f,.06f,.10f,.60f,0.0103634497f,0.0614293081f,.45f,.15f,1.24f,1u},
    /* in(80)      inter(150)                                         low(220)     high(1500) */
    {0.00520871499f,0.00972203122f, 24.0f,2.6f,1.5f,.10f,.10f,1.05f,0.0141945791f,0.0893981296f,.50f,.55f,.284f,2u},
    /* in(120)     inter(250)                                         low(220)     high(1600) */
    {0.0077927773f,0.0160990418f, 48.0f,3.4f,1.4f,.20f,.08f,.95f,0.0141945791f,0.0947930501f,.50f,1.0f,.187f,3u}
};
#define SL_PRES   0.16412389f   /* frost_onepole(1500) per substep, as the amp heads */
#define SL_BASS   0.0077927773f   /* frost_onepole(60) */
#define SL_AA_CLN 0.511527356f   /* frost_onepole(8000) */
#define SL_AA_LD  0.343659226f   /* frost_onepole(4000) */
#define SL_MILLER 0.246562007f   /* frost_onepole(2500) */
#define SL_DC     0.00195964765f   /* frost_onepole(15) */
#define SL_BRIGHT 0.135755248f   /* frost_onepole(1200), 1x rate */
FROST_XCODE FROST_COLD void frost_sl100_reset(FrostSl100 *s)
{memset(s,0,sizeof(*s));s->channel=3u;}
#include "../../engine/overlay_far_on.h"
/* Share the paired arithmetic during ramps too; a one-sample call preserves
 * filter history without keeping a second copy of the amp in the overlay. */
FROST_HOT FROST_NOINLINE FROST_OVL(sl100) float frost_sl100_sample(FrostSl100 *s,float x,const float *p)
{float y;frost_sl100_block(s,&x,&y,1u,p,0);return y;}
/* Paired 2x substeps share clip reciprocals; each stage still consumes its
 * two samples in order. Knob values and state histories stay in locals for
 * the block. Tests retain the old scalar implementation as an independent
 * rounding reference. No filter, state or latency change. */
FROST_HOT FROST_NOINLINE FROST_OVL_SECTION(sl100) FROST_AMP_CLIP_OPT void frost_sl100_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start)
{
    FrostSl100 *s=(FrostSl100 *)state;
    unsigned mode=(unsigned)(p[0]+.5f),ch=mode<2u?0u:mode<4u?1u:2u,bright=mode==1u||mode==3u,i,j;
    const Sl100Voice *v=&sl100_voice[ch];
    float gain=p[1]*.01f,b=p[2]*.01f,m=p[3]*.01f,t=p[4]*.01f,master=p[6]*.02f;
    float drive=.2f+v->drive*gain*gain,low=.2f+2.4f*b*b,mid=v->mids*(.12f+2.0f*m*m),high=.2f+2.4f*t*t;
    float inv_den=1.0f/(.7f+.25f*b+.2f*t),inv_power=1.0f/(.2f+v->power),base=(.2f+master*master)*v->power;
    float lt=(low-high)*inv_den,mt=(mid-high)*inv_den,ht=high*inv_den;
    float aa=ch==2u?SL_AA_LD:SL_AA_CLN,in=v->in,inter=v->inter,stage=v->stage,bias=v->bias,sag=v->sag;
    float lowc=v->lowc,highc=v->highc,pres=v->pres*2.0f*(p[5]*.01f),depth=v->depth,tight=2.0f*v->in,brt=1.6f-1.4f*gain;
    float b2=bias*bias,K=27.0f+9.0f*b2,nb=bias*(27.0f+b2),out_gain=v->trim*master*frost_level(p[7]);
    float attack=frost_time_ms(20.0f),release=frost_time_ms(180.0f);
    float h0=s->hp_in,zt=s->tight,zb=s->bright,zl=s->low,zm=s->mid,zp=s->pres,bs=s->bass;
    float a0=s->aa[0],a1=s->aa[1],zd=s->dc,env=s->env,prev=s->prev;
    unsigned stages=v->stages;
    float wb[64];
    (void)p_start;
    unsigned aam=(unsigned)(p[8]+.5f);if(aam>1u)aam=1u;   /* AA (p[8]): 0 STOCK, 1 allpass_2x_AA */
    if(n>64u){frost_sl100_block(state,x,out,64u,p,p_start);frost_sl100_block(state,x+64,out+64,n-64u,p,p_start);return;}   /* two-pass run: 64 at a time */
    if(ch!=s->channel){s->channel=ch;s->zero=frost_soft_clip(v->bias);}
    if(aam){
        /* AA (2026-12-29): allpass_2x_AA -- the whole clip chain (input high-pass -> the cascaded biased stages ->
         * tone network -> power clip -> presence/bass/reduction) runs up the published s1 lattice at 96 kHz, ADAA1 on
         * both substreams (even, then odd), back down. The one-pole filters run at the OS rate (a96 = a48/(2-a48));
         * the bright cap and the tight input high-pass stay at 48 kHz (input conditioning ahead of the lattice).
         * The lattice is inline (aa_os[0..11]); the ADAA1 holders are aa_h[0..2] (the cascaded stages) and aa_h[3]
         * (the power stage). The envelope follows the decimated output at the 48 kHz rate. */
        float *zup=s->aa_os,*zdn=s->aa_os+6;
        float in96=in/(2.0f-in),inter96=inter/(2.0f-inter),miller96=SL_MILLER/(2.0f-SL_MILLER);
        float lowc96=lowc/(2.0f-lowc),highc96=highc/(2.0f-highc);
        float pres96=SL_PRES/(2.0f-SL_PRES),bass96=SL_BASS/(2.0f-SL_BASS),aa96=aa/(2.0f-aa),cbias=frost_soft_clip(bias);
        for(i=0;i<n;++i){
            float xi=x[i],u,w,lu,lv,ru,rv,mu,mv;
            if(bright){zb+=SL_BRIGHT*(xi-zb);xi+=brt*(xi-zb);}   /* 48 kHz: ahead of the lattice */
            if(ch==2u){zt+=tight*(xi-zt);xi-=zt;}
            hr_hiir_int(zup,xi,&u,&w);                       /* 48 -> 96 */
            h0+=in96*(u-h0);u=(u-h0)*drive;h0+=in96*(w-h0);w=(w-h0)*drive;
            for(j=0;j<stages;++j){
                if(j){float h=s->hp[j];h+=inter96*(u-h);u=(u-h)*stage;h+=inter96*(w-h);w=(w-h)*stage;s->hp[j]=h;}
                if(ch){float z=s->miller[j];z+=miller96*(u-z);u=z;z+=miller96*(w-z);w=z;s->miller[j]=z;}
                u=frost_soft_clip_aa(s->aa_h+j,u+bias)-cbias;   /* the biased stage clip, ADAA1 */
                w=frost_soft_clip_aa(s->aa_h+j,w+bias)-cbias;
            }
            zl+=lowc96*(u-zl);lu=zl;ru=u-lu;zm+=highc96*(ru-zm);mu=zm;   /* the tone network at the OS rate */
            zl+=lowc96*(w-zl);lv=zl;rv=w-lv;zm+=highc96*(rv-zm);mv=zm;
            out[i]=u*ht+lu*lt+mu*mt;
            wb[i]=w*ht+lv*lt+mv*mt;
        }
        for(i=0;i<n;++i){
            float u=out[i],w=wb[i],c,yu,yw,w48,den=1.0f+sag*env;
            u=frost_soft_clip_aa(s->aa_h+3,base*u/den);u*=inv_power;   /* the power clip, ADAA1 */
            w=frost_soft_clip_aa(s->aa_h+3,base*w/den);w*=inv_power;
            zp+=pres96*(u-zp);u+=(u-zp)*pres;bs+=bass96*(u-bs);u+=depth*bs;a0+=aa96*(u-a0);a1+=aa96*(a0-a1);yu=a1;
            zp+=pres96*(w-zp);w+=(w-zp)*pres;bs+=bass96*(w-bs);w+=depth*bs;a0+=aa96*(w-a0);a1+=aa96*(a0-a1);yw=a1;
            w48=hr_hiir_dec(zdn,yu,yw);            /* 96 -> 48 (the allpass decimation replaces the y*=.5 averaging) */
            c=frost_absf(w48);env+=(c-env)*(c>env?attack:release);
            zd+=SL_DC*(w48-zd);out[i]=(w48-zd)*out_gain;
        }
        s->hp_in=h0;s->tight=zt;s->bright=zb;s->low=zl;s->mid=zm;s->pres=zp;s->bass=bs;
        s->aa[0]=a0;s->aa[1]=a1;s->dc=zd;s->env=env;s->prev=x[n-1];   /* the stock path's last-input tracker (unused in the AA branch, but a switch back to STOCK must not read a stale value) */
        return;
    }
    /* Two passes (2026-12-24), as the amp heads: the input-only stages over the block (u in out[], w in wb[]), then the
     * power stage with the sag, whose clip also does the sag's divide (frost_amp_clip2_sag). At most 64 samples. */
    for(i=0;i<n;++i){
        float xi=x[i],u,w,lu,lv,ru,rv,mu,mv;
        if(bright){zb+=SL_BRIGHT*(xi-zb);xi+=brt*(xi-zb);}
        if(ch==2u){zt+=tight*(xi-zt);xi-=zt;}
        u=.5f*(prev+xi);w=xi;
        h0+=in*(u-h0);u=(u-h0)*drive;h0+=in*(w-h0);w=(w-h0)*drive;
        for(j=0;j<stages;++j){
            if(j){float h=s->hp[j];h+=inter*(u-h);u=(u-h)*stage;h+=inter*(w-h);w=(w-h)*stage;s->hp[j]=h;}
            if(ch){float z=s->miller[j];z+=SL_MILLER*(u-z);u=z;z+=SL_MILLER*(w-z);w=z;s->miller[j]=z;}
            frost_amp_clip2b(&u,&w,bias,K,nb);
        }
        zl+=lowc*(u-zl);lu=zl;ru=u-lu;zm+=highc*(ru-zm);mu=zm;
        zl+=lowc*(w-zl);lv=zl;rv=w-lv;zm+=highc*(rv-zm);mv=zm;
        out[i]=u*ht+lu*lt+mu*mt;
        wb[i]=w*ht+lv*lt+mv*mt;
        prev=xi;
    }
    for(i=0;i<n;++i){
        float u=out[i],w=wb[i],c,y;
        frost_amp_clip2_sag(&u,&w,base,1.0f+sag*env);u*=inv_power;w*=inv_power;
        zp+=SL_PRES*(u-zp);u+=(u-zp)*pres;bs+=SL_BASS*(u-bs);u+=depth*bs;a0+=aa*(u-a0);a1+=aa*(a0-a1);y=a1;
        zp+=SL_PRES*(w-zp);w+=(w-zp)*pres;bs+=SL_BASS*(w-bs);w+=depth*bs;a0+=aa*(w-a0);a1+=aa*(a0-a1);y+=a1;
        y*=.5f;
        c=frost_absf(y);env+=(c-env)*(c>env?attack:release);
        zd+=SL_DC*(y-zd);out[i]=(y-zd)*out_gain;
    }
    s->hp_in=h0;s->tight=zt;s->bright=zb;s->low=zl;s->mid=zm;s->pres=zp;s->bass=bs;
    s->aa[0]=a0;s->aa[1]=a1;s->dc=zd;s->env=env;s->prev=prev;
}
#if defined(FROST_OVERLAYS) && defined(__arm__) && defined(GP5_FIRMWARE)
/* The clip range check saves 16 bytes in this overlay. Keep subsequent
 * XFLASH addresses fixed without copying the padding into LARGE. */
__attribute__((section(".ovl_gap.sl100"),used,noinline,naked))
void frost_sl100_layout_gap(void){__asm__ volatile(".space 16");}
#endif
#include "../../engine/overlay_far_off.h"
#ifdef FROST_OVERLAYS
FrostBlockFn frost_sl100_block_kernel=0;        /* set by frost_ovl_load to the loaded copy */
#else
FrostBlockFn frost_sl100_block_kernel=frost_sl100_block;
#endif
