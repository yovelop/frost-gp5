#include "drives2.h"
#include "../common/frost_dsp.h"
#include "../common/frost_bass.h"
#include "../common/horse_os_fir.h"   /* the AA mode's lattice (hr_hiir_int / dec, 2026-12-29) */
#include "../../engine/hot_code.h"
#include "../../engine/overlay_far_on.h"
/* Topologies follow public circuit descriptions of the inspiring pedals; the
 * values are Frost's own approximations, not measured from units. Values are
 * normalized: 1.0 ~ a hot pickup peak. Cache slots start at an impossible
 * control value (-1000) so the first sample computes every derived gain. */
#define D2_UNSET (-1000.0f)
void frost_drive2_reset(FrostDrive2 *s)
{unsigned i;for(i=0;i<FROST_DRIVE2_STATE;++i)s->z[i]=0.0f;for(i=16;i<FROST_DRIVE2_STATE;i+=2)s->z[i]=D2_UNSET;}
static inline __attribute__((always_inline)) float d2_out(float y){return frost_rail(y,8.0f);}
/* Regalia-Mitra peaking section (as CALI EQ / EQ-9): exactly K at the centre,
 * unity far away; k1 = -cos(w0), k2 = (1-tan(B/2))/(1+tan(B/2)). */
static inline __attribute__((always_inline)) float d2_peak(float *st,float x,float k1,float k2,float K)
{
    float v=x-k2*st[1],u=v-k1*st[0],a=k2*v+st[1];
    st[1]=k1*u+st[0];st[0]=u;
    return 0.5f*(1.0f+K)*x+0.5f*(1.0f-K)*a;
}
/* Cached knob -> gain: recomputes only when the control moved. */
static inline __attribute__((always_inline)) float d2_db_cached(float *last,float value,float db)
{if(value!=last[0]){last[0]=value;last[1]=frost_db_to_gain(db);}return last[1];}
/* INSTR = BASS voicing (effects/common/frost_bass.h): crossover Hz, output low-pass on the model (0: none),
 * the sign the model is added with (no notch at the crossover) and the loudness trim (tests/test_bass_mode.py). */
#define SD1_XOVER 160.0f
#define SD1_SIGN (-1.0f)
#define SD1_TRIM 1.0f
#define MT2_XOVER 200.0f
#define MT2_LPF 5000.0f
#define MT2_SIGN (-1.0f)
#define MT2_TRIM 1.0f
#define HM2_XOVER 200.0f
#define HM2_LPF 5000.0f
#define HM2_SIGN (-1.0f)
#define HM2_TRIM 1.0f
#define FZ2_XOVER 200.0f
#define FZ2_LPF 5000.0f
#define FZ2_SIGN (-1.0f)
#define FZ2_TRIM 1.0f

/* SD-1-style: the same non-inverting clipping amp family as the TS (only
 * content above the 720 Hz 4.7k/47n corner is amplified, the 51 pF feedback
 * cap narrows the bandwidth as DRIVE rises), but with a 1M DRIVE pot (more
 * gain) and ASYMMETRIC diodes (one diode one way, two the other: even
 * harmonics), then a simpler, brighter tone stage. State: 0 hp, 1 bandwidth,
 * 2 ADAA, 4 tone, 5 high cut, 6 out hp. */
/* 2026-12-19: block entry. The knob terms (gain, the bandwidth pole with its two divisions, tone
 * blend, level) are worked out once a block, then sd1_core runs per sample with them in locals:
 * the same expressions on the same values, so bit-identical to sd1_step per sample
 * (tests/block_reference.h ref_sd1_sample). The sample entry is a one-sample block.
 * AA (p[4], 2026-12-29): 0 STOCK, 1 allpass_2x_AA -- the clip section (asymmetric
 * scale -> ADAA1 soft clip -> dry blend) runs up the published s1 lattice at 96 kHz,
 * ADAA1 on both substreams (even, then odd), back down; the dry blend joins at 48 kHz
 * after the decimator (linear, so it passes through unchanged). The lattice state is
 * the modulation workspace (s->osfir->in_r[0..11]); the ADAA1 holder stays the stock
 * clipper state z[2], at the running rate. */
static inline __attribute__((always_inline)) float sd1_core(FrostDrive2 *s,float x,float g,float a_bw,float tb,float lv,unsigned aa)
{
    float v,y,lp,out;
    v=frost_hp(&s->z[0],x,frost_onepole(720.0f))*g;
    v=frost_lp(&s->z[1],v,a_bw);
    if(aa){
        float ye,yo;
        hr_hiir_int(s->osfir->in_r,v,&ye,&yo);
        ye=(ye>=0.0f?ye*(1.0f/0.45f):ye*(1.0f/0.9f));
        ye=frost_soft_clip_aa(&s->z[2],ye);
        ye=x+(ye>=0.0f?0.45f:0.9f)*ye;
        yo=(yo>=0.0f?yo*(1.0f/0.45f):yo*(1.0f/0.9f));
        yo=frost_soft_clip_aa(&s->z[2],yo);
        yo=x+(yo>=0.0f?0.45f:0.9f)*yo;
        y=hr_hiir_dec(s->osfir->in_r+6,ye,yo);   /* the decimated, already dry-blended substreams are the clip section's output */
    }else{
        y=v>=0.0f?v*(1.0f/0.45f):v*(1.0f/0.9f);
        y=frost_soft_clip_aa(&s->z[2],y);
        y=x+(y>=0.0f?0.45f:0.9f)*y;
    }
    lp=frost_lp(&s->z[4],y,frost_onepole(1000.0f));
    out=lp+tb*(y-lp);
    out=frost_lp(&s->z[5],out,frost_onepole(8000.0f));
    out=frost_hp(&s->z[6],out,frost_onepole(20.0f));
    return d2_out(0.85f*out*lv);
}
FROST_HOT FROST_NOINLINE FROST_OVL(sd1) void frost_sd1_block(void *state,const float *xs,float *ys,unsigned n,const float *p,const float *p_start)
{
    FrostDrive2 *s=(FrostDrive2 *)state;
    const float t=p[0]*0.01f,rd=1e6f*t*t,g=(10e3f+rd)*(1.0f/4.7e3f),tone=p[1]*0.01f,tb=0.1f+1.2f*tone,lv=frost_level(p[2]);
    float fc=1.0f/(2.0f*FROST_PI*(10e3f+rd)*51e-12f),a_bw;(void)p_start;
    if(fc>16000.0f)fc=16000.0f;
    a_bw=frost_onepole(fc);
    unsigned aa=(unsigned)(p[4]+0.5f);if(aa>1u)aa=1u;   /* AA (p[4]): read here, a change takes effect on the next block */
    {FROST_BASS_LOOP(frost_bass_on(p[3]),&s->z[14],&s->z[15],&s->z[27],xs,ys,n,SD1_XOVER,20.0f,0.0f,lv,SD1_SIGN,SD1_TRIM,sd1_core(s,h_,g,a_bw,tb,lv,aa));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(sd1) float frost_sd1_sample(FrostDrive2 *s,float x,const float *p)
{float y;frost_sd1_block(s,&x,&y,1u,p,0);return y;}

/* MT-2-style: a first gain stage whose input is pre-emphasised above
 * ~700 Hz, light clipping, a second high-gain stage on DIST with hard
 * clipping, two fixed high cuts against fizz, then the active EQ: LOW shelf
 * (~120 Hz), a sweepable MIDDLE peak (MID FREQ 200..5000 Hz, ~1.2 octaves)
 * and a HIGH shelf (~4 kHz), each +/-15 dB. State: 0..7 signal path, 8/9
 * shelves, 10/11 mid section, 12 out hp, 16.. caches (value, derived). */
static inline __attribute__((always_inline)) float d2_tan_small(float a){float a2=a*a;return a*(1.0f+a2*(0.33333333f+a2*0.13333333f));}
/* 9-slot work: knob caches once per block, then the signal path per sample with the
 * derived values in locals (bit-identical to per-sample calls). The per-sample entry is
 * a one-sample block.
 * AA (p[7], 2026-12-29): 0 STOCK, 1 allpass_2x_AA -- the clip section (light soft
 * clip -> 6 kHz low-pass -> hard clip on DIST) runs up the published s1 lattice at
 * 96 kHz, ADAA1 on both substreams (even, then odd), back down; the low-pass
 * between the clips runs at the OS rate too (a96 = a48/(2-a48), folded at compile
 * time). The two fixed high cuts after the clips stay at 48 kHz. The lattice state
 * is the modulation workspace (s->osfir->in_r[0..11]); the ADAA1 holders stay the
 * stock clipper states z[2] / z[4], at the running rate. */
static inline __attribute__((always_inline)) float mt2_step(FrostDrive2 *s,float x,float g,float gl,float gm,float gh,float k1,float k2,float lv,unsigned aa)
{
        float h,v;
        h=frost_hp(&s->z[0],x,frost_onepole(80.0f));
        v=h+2.0f*frost_hp(&s->z[1],h,frost_onepole(700.0f));
        if(aa){
            float a6k=frost_onepole(6000.0f),a6k96=a6k/(2.0f-a6k),ye,yo;
            hr_hiir_int(s->osfir->in_r,v,&ye,&yo);
            ye=1.5f*frost_soft_clip_aa(&s->z[2],ye*(2.5f/1.5f));
            ye=frost_lp(&s->z[3],ye,a6k96);
            ye=0.6f*frost_hard_clip_aa(&s->z[4],ye*g*(1.0f/0.6f));
            yo=1.5f*frost_soft_clip_aa(&s->z[2],yo*(2.5f/1.5f));
            yo=frost_lp(&s->z[3],yo,a6k96);
            yo=0.6f*frost_hard_clip_aa(&s->z[4],yo*g*(1.0f/0.6f));
            v=hr_hiir_dec(s->osfir->in_r+6,ye,yo);
        }else{
            v=1.5f*frost_soft_clip_aa(&s->z[2],v*(2.5f/1.5f));
            v=frost_lp(&s->z[3],v,frost_onepole(6000.0f));
            v=0.6f*frost_hard_clip_aa(&s->z[4],v*g*(1.0f/0.6f));
        }
        v=frost_lp(&s->z[6],v,frost_onepole(5500.0f));
        v=frost_lp(&s->z[7],v,frost_onepole(9000.0f));
        v+=(gl-1.0f)*frost_lp(&s->z[8],v,frost_onepole(120.0f));
        v=d2_peak(&s->z[10],v,k1,k2,gm);
        v+=(gh-1.0f)*frost_hp(&s->z[9],v,frost_onepole(4000.0f));
        v=frost_hp(&s->z[12],v,frost_onepole(20.0f));
        return d2_out(0.9f*v*lv);
}
FROST_HOT FROST_NOINLINE FROST_OVL(mt2) void frost_mt2_block(void *state,const float *xs,float *ys,unsigned n,const float *p,const float *p_start)
{
    FrostDrive2 *s=(FrostDrive2 *)state;float g,gl,gm,gh,k1,k2,lv;(void)p_start;
    if(p[0]!=s->z[16]){s->z[16]=p[0];s->z[17]=frost_taper_log(p[0],0.4f,8.55074679f);}   /* 0.4 .. 150 */
    if(p[3]!=s->z[24]){float w0=2.0f*FROST_PI*p[3]*(1.0f/FROST_FS),tb=d2_tan_small(0.42794f*w0);
        s->z[24]=p[3];s->z[25]=-frost_sin01(p[3]*(1.0f/FROST_FS)+0.25f);s->z[26]=(1.0f-tb)/(1.0f+tb);}
    g=s->z[17];gl=d2_db_cached(&s->z[18],p[1],p[1]);gm=d2_db_cached(&s->z[20],p[2],p[2]);gh=d2_db_cached(&s->z[22],p[4],p[4]);
    k1=s->z[25];k2=s->z[26];lv=frost_level(p[5]);
    unsigned aa=(unsigned)(p[7]+0.5f);if(aa>1u)aa=1u;   /* AA (p[7]): read here, a change takes effect on the next block */
    {FROST_BASS_LOOP(frost_bass_on(p[6]),&s->z[14],&s->z[15],&s->z[27],xs,ys,n,MT2_XOVER,20.0f,MT2_LPF,lv,MT2_SIGN,MT2_TRIM,mt2_step(s,h_,g,gl,gm,gh,k1,k2,lv,aa));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(mt2) float frost_mt2_sample(FrostDrive2 *s,float x,const float *p)
{float y;frost_mt2_block(s,&x,&y,1u,p,0);return y;}

/* HM-2-style: transistor input stage, a high-gain stage on DIST with
 * silicon diodes hard clipping to ground, then the active "color mix": LOW
 * drives a resonant peak near 100 Hz, HIGH two peaks near 1 kHz and 2.2 kHz.
 * Each knob is +/-15 dB with 50 flat; both at 100 is the famous saw-like
 * Swedish tone. State: 0..5 signal path, 6/7 low, 8/9 and 10/11 high peaks,
 * 12 out hp, 13 final high cut, 16.. caches (22: boost compensation).
 * AA (p[5], 2026-12-29): 0 STOCK, 1 allpass_2x_AA -- the clip section (soft
 * clip -> 7 kHz low-pass -> hard clip) runs up the published s1 lattice at
 * 96 kHz, ADAA1 on both substreams (even, then odd), back down; the low-pass
 * between the clips runs at the OS rate too (a96 = a48/(2-a48), folded at
 * compile time). The color mix stays at 48 kHz. The lattice state is the
 * modulation workspace (s->osfir->in_r[0..11]); the ADAA1 holders stay the
 * stock clipper states z[1] / z[3], at the running rate. */
static inline __attribute__((always_inline)) float hm2_step(FrostDrive2 *s,float x,float g,float kl,float kh,float ob,float lv,unsigned aa)
{
        float v;
        v=3.0f*frost_hp(&s->z[0],x,frost_onepole(50.0f));
        if(aa){
            float a7k=frost_onepole(7000.0f),a7k96=a7k/(2.0f-a7k),ye,yo;
            hr_hiir_int(s->osfir->in_r,v,&ye,&yo);
            ye=2.0f*frost_soft_clip_aa(&s->z[1],0.5f*ye);
            ye=frost_lp(&s->z[2],ye,a7k96);
            ye=0.5f*frost_hard_clip_aa(&s->z[3],ye*g*2.0f);
            yo=2.0f*frost_soft_clip_aa(&s->z[1],0.5f*yo);
            yo=frost_lp(&s->z[2],yo,a7k96);
            yo=0.5f*frost_hard_clip_aa(&s->z[3],yo*g*2.0f);
            v=hr_hiir_dec(s->osfir->in_r+6,ye,yo);
        }else{
            v=2.0f*frost_soft_clip_aa(&s->z[1],0.5f*v);
            v=frost_lp(&s->z[2],v,frost_onepole(7000.0f));
            v=0.5f*frost_hard_clip_aa(&s->z[3],v*g*2.0f);
        }
        v=frost_lp(&s->z[5],v,frost_onepole(6500.0f));
        v=d2_peak(&s->z[6],v,-0.999914328f,0.986879553f,kl);    /* 100 Hz, 1.4 oct */
        v=d2_peak(&s->z[8],v,-0.991444861f,0.920272465f,kh);    /* 1 kHz, 0.9 oct */
        v=d2_peak(&s->z[10],v,-0.958819735f,0.832267771f,kh);   /* 2.2 kHz, 0.9 oct */
        v=frost_lp(&s->z[13],v,frost_onepole(9000.0f));
        v=frost_hp(&s->z[12],v,frost_onepole(20.0f));
        return d2_out(ob*v*lv);
}
FROST_HOT FROST_NOINLINE FROST_OVL(hm2) void frost_hm2_block(void *state,const float *xs,float *ys,unsigned n,const float *p,const float *p_start)
{
    FrostDrive2 *s=(FrostDrive2 *)state;float g,kl,kh,ob,lv;(void)p_start;
    if(p[0]!=s->z[16]){s->z[16]=p[0];s->z[17]=frost_taper_log(p[0],2.0f,6.64385619f);}   /* 2 .. 200 */
    if(p[1]!=s->z[18] || p[2]!=s->z[20]){float dl=0.3f*(p[1]-50.0f),dh=0.3f*(p[2]-50.0f);
        s->z[18]=p[1];s->z[20]=p[2];s->z[19]=frost_db_to_gain(dl);s->z[21]=frost_db_to_gain(dh);
        /* Boosts are partly level-compensated (half of HIGH, a quarter of LOW)
         * so 100/100 stays loud but inside the output rail. */
        s->z[22]=frost_db_to_gain(-0.5f*(dh>0.0f?dh:0.0f)-0.25f*(dl>0.0f?dl:0.0f));}
    g=s->z[17];kl=s->z[19];kh=s->z[21];ob=0.55f*s->z[22];lv=frost_level(p[3]);
    unsigned aa=(unsigned)(p[5]+0.5f);if(aa>1u)aa=1u;   /* AA (p[5]): read here, a change takes effect on the next block */
    {FROST_BASS_LOOP(frost_bass_on(p[4]),&s->z[14],&s->z[15],&s->z[27],xs,ys,n,HM2_XOVER,20.0f,HM2_LPF,lv,HM2_SIGN,HM2_TRIM,hm2_step(s,h_,g,kl,kh,ob,lv,aa));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(hm2) float frost_hm2_sample(FrostDrive2 *s,float x,const float *p)
{float y;frost_hm2_block(s,&x,&y,1u,p,0);return y;}

/* FZ-2-style: three MODEs. BOOST: a clean-ish 0..+20 dB boost with a soft
 * ceiling. I: two transistor fuzz stages (biased first stage: asymmetric,
 * even harmonics; very soft second stage). II: more gain and a fixed mid
 * scoop near 700 Hz (about -10 dB) for a heavier, modern fuzz. BASS
 * (~120 Hz) and TREBLE (~2.5 kHz) shelves are +/-12 dB, 50 flat. State: 0..3
 * signal path, 4/5 scoop, 6/7 shelves, 8 out hp, 16.. caches.
 * AA (p[6], 2026-12-29): 0 STOCK, 1 allpass_2x_AA -- the clip section runs up
 * the published s1 lattice at 96 kHz, ADAA1 on both substreams (even, then
 * odd), back down: MODE 0 wraps the single soft clip; MODES 1/2 wrap the
 * biased soft clip -> germanium clip -> 5 kHz low-pass (the low-pass runs at
 * the OS rate too, a96 = a48/(2-a48), folded at compile time; the scoop peak
 * stays at 48 kHz after the decimator). The lattice state is the modulation
 * workspace (s->osfir->in_r[0..11]); the ADAA1 holders stay the stock clipper
 * states z[1] / z[2], at the running rate. */
static inline __attribute__((always_inline)) float fz2_step(FrostDrive2 *s,float x,unsigned mode,float g,float gb,float gt,float lv,float mf,unsigned aa)
{
        float h,v;
        h=frost_hp(&s->z[0],x,frost_onepole(40.0f));
        if(mode==0u){
            if(aa){
                float ye,yo;
                hr_hiir_int(s->osfir->in_r,h*g*(1.0f/1.5f),&ye,&yo);
                ye=1.5f*frost_soft_clip_aa(&s->z[1],ye);
                yo=1.5f*frost_soft_clip_aa(&s->z[1],yo);
                v=hr_hiir_dec(s->osfir->in_r+6,ye,yo);
            }else v=1.5f*frost_soft_clip_aa(&s->z[1],h*g*(1.0f/1.5f));
        }else{
            v=h*g;
            if(aa){
                float a5k=frost_onepole(5000.0f),a5k96=a5k/(2.0f-a5k),ye,yo;
                hr_hiir_int(s->osfir->in_r,v,&ye,&yo);
                ye=frost_soft_clip_aa(&s->z[1],ye>=0.0f?ye:ye*(1.0f/0.6f));   /* biased stage: lower knee one way */
                if(ye<0.0f)ye*=0.6f;
                ye=0.7f*frost_germanium_clip_aa(&s->z[2],ye*(4.0f/0.7f));
                ye=frost_lp(&s->z[3],ye,a5k96);
                yo=frost_soft_clip_aa(&s->z[1],yo>=0.0f?yo:yo*(1.0f/0.6f));
                if(yo<0.0f)yo*=0.6f;
                yo=0.7f*frost_germanium_clip_aa(&s->z[2],yo*(4.0f/0.7f));
                yo=frost_lp(&s->z[3],yo,a5k96);
                v=hr_hiir_dec(s->osfir->in_r+6,ye,yo);
            }else{
                v=frost_soft_clip_aa(&s->z[1],v>=0.0f?v:v*(1.0f/0.6f));   /* biased stage: lower knee one way */
                if(v<0.0f)v*=0.6f;
                v=0.7f*frost_germanium_clip_aa(&s->z[2],v*(4.0f/0.7f));
                v=frost_lp(&s->z[3],v,frost_onepole(5000.0f));
            }
            if(mode==2u)v=1.6f*d2_peak(&s->z[4],v,-0.995804928f,0.898423723f,0.31622777f);   /* 700 Hz, 1.6 oct */
        }
        v+=(gb-1.0f)*frost_lp(&s->z[6],v,frost_onepole(120.0f));
        v+=(gt-1.0f)*frost_hp(&s->z[7],v,frost_onepole(2500.0f));
        v=frost_hp(&s->z[8],v,frost_onepole(20.0f));
        return d2_out(v*lv*mf);
}
FROST_HOT FROST_NOINLINE FROST_OVL(fz2) void frost_fz2_block(void *state,const float *xs,float *ys,unsigned n,const float *p,const float *p_start)
{
    FrostDrive2 *s=(FrostDrive2 *)state;unsigned mode=p[4]>1.5f?2u:p[4]>0.5f?1u:0u;float g,gb,gt,lv,mf;(void)p_start;
    if(p[0]!=s->z[16] || p[4]!=s->z[24]){s->z[16]=p[0];s->z[24]=p[4];
        s->z[17]=mode==0u?frost_taper_log(p[0],1.0f,3.32192809f):frost_taper_log(p[0],mode==1u?8.0f:16.0f,5.32192809f);}
    g=s->z[17];gb=d2_db_cached(&s->z[18],p[1],0.24f*(p[1]-50.0f));gt=d2_db_cached(&s->z[20],p[2],0.24f*(p[2]-50.0f));
    lv=frost_level(p[3]);mf=mode==0u?1.0f:0.9f;
    unsigned aa=(unsigned)(p[6]+0.5f);if(aa>1u)aa=1u;   /* AA (p[6]): read here, a change takes effect on the next block */
    {FROST_BASS_LOOP(frost_bass_on(p[5]),&s->z[14],&s->z[15],&s->z[27],xs,ys,n,FZ2_XOVER,20.0f,FZ2_LPF,lv,FZ2_SIGN,FZ2_TRIM,fz2_step(s,h_,mode,g,gb,gt,lv,mf,aa));}
}
FROST_HOT FROST_NOINLINE FROST_OVL(fz2) float frost_fz2_sample(FrostDrive2 *s,float x,const float *p)
{float y;frost_fz2_block(s,&x,&y,1u,p,0);return y;}

#include "../../engine/overlay_far_off.h"
