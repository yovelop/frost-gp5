#ifndef FROST_OVERDRIVE_H
#define FROST_OVERDRIVE_H
/* Native 48 kHz baseline. Three caller-owned floats plus the AA mode's state
 * (2026-12-29): aa[0..23] the allpass lattice (2x: aa[0..11], 4x: aa[0..23]),
 * hz[0..1] the ADAA1 hard clipper's previous input and its cached F. No
 * workspace/heap. Parameters: drive multiplier [1,20], tone [0,1], output level
 * [0,2], AA 0..2. */
typedef struct { float previous, highpass, tone; float aa[24],hz[2]; } FrostOverdrive;
void frost_overdrive_reset(FrostOverdrive *s);
float frost_overdrive_sample(FrostOverdrive *s,float input,const float *parameters);
#endif
