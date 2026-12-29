#ifndef FROST_VINTAGE_FUZZ_H
#define FROST_VINTAGE_FUZZ_H
#include "../common/frost_bass.h"
typedef struct { float previous,lp,hp,bias,aa[2]; float aa_os[12]; FrostBassSplit bass; } FrostVintageFuzz;   /* aa: 32d ADAA states; aa_os[0..5] up s1 / aa_os[6..11] down s1: the AA mode's lattice (2026-12-29) */
void frost_vintage_fuzz_reset(FrostVintageFuzz *s);
float frost_vintage_fuzz_sample(FrostVintageFuzz *s,float x,const float *p);
void frost_vintage_fuzz_block(void *state,const float *x,float *out,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
