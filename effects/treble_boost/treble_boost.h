#ifndef FROST_TREBLE_BOOST_H
#define FROST_TREBLE_BOOST_H
/* aa[0..23]: the AA mode's allpass lattice (2x: aa[0..11], 4x: aa[0..23]);
 * gz[0]: the ADAA1 germanium clipper's previous input (2026-12-29). */
typedef struct { float hp,dc,lp; float aa[24],gz[1]; } FrostTrebleBoost;
void frost_treble_boost_reset(FrostTrebleBoost *s);
float frost_treble_boost_sample(FrostTrebleBoost *s,float x,const float *p);
void frost_treble_boost_block(void *state,const float *x,float *y,unsigned n,const float *p,const float *p_start);   /* settled block entry */
#endif
