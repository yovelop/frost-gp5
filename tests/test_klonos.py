"""KLONOS (117): the oversampled Centaur -- the Klon Centaur's topology with the dirt path run above
the sample rate (effects/klonos, effects/common/centaur_os.h). OS picks the dirt path's
anti-aliasing: 2X/3X interpolate up and box-average down (plain clippers); HB uses a halfband IIR
pair at 2x; HB4X cascades the halfband pair at 4x; HB+AA adds ADAA1 to the HB clippers; AA2/AA3/AA4
keep the cheap N-times interpolation but clip with ADAA1 ("fast ADAA2"); A2t clips at the sample
rate with ADAA2 true (cubic-knee segment mean); A22 uses 2x interpolation with ADAA2 true; A3f uses
3x interpolation with fast ADAA3; x2f uses 2x polyphase 8-tap FIR interpolation with plain clippers;
pw4 adds fast ADAA4 (the four-sample window) -- the cleanest oversampled path. Through the real
registry and its block entry (tests/new_effects_host.c). Host evidence only; the DSP cost in
load_costs.h is an estimate until the pedal measures it."""
import ctypes as ct,math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
GAIN,TREBLE,OUTPUT,OS,INSTR=range(5)
NOS=13   # the OS switch is stepped 0..12
def noise(n,a=.3,seed=1):
    out=[];s=seed
    for _ in range(n):s=(s*1103515245+12345)&0x7fffffff;out.append(a*(s/0x3fffffff-1.))
    return out
def logsw(f0,f1,n,a=.25):
    """A log sweep f0->f1 over n samples (cumulative phase)."""
    out=[];T=n/FS;ph=0.
    for i in range(n):
        t=i/FS;f=f0*(f1/f0)**(t/T);ph+=2*math.pi*f/FS;out.append(a*math.sin(ph))
    return out
def foldback(y,flo=1000.,fhi=4000.,nb=12):
    """Fold-back energy below the sweep's floor: the RMS of a bank of one-frequency amplitudes
    over [flo,fhi]. A plain-clipped interpolation leaves more here than the ADAA1 modes."""
    s=0.
    for k in range(nb):s+=tone(y,flo+(k+0.5)*(fhi-flo)/nb)**2
    return math.sqrt(s)
class KlonOsTests(Probe,unittest.TestCase):
    TYPE=117;NAME='klonos'
    # one set per OS mode (0..10), for the parity checks
    SETS=[{},{GAIN:80.},{OS:1.,GAIN:100.,TREBLE:80.,OUTPUT:70.},{INSTR:1.,GAIN:60.,OUTPUT:60.},
          {GAIN:0.,TREBLE:0.,OUTPUT:0.,OS:1.,INSTR:1.},{OS:2.,GAIN:70.,TREBLE:60.},{OS:3.,GAIN:80.,OUTPUT:70.},
          {OS:4.,GAIN:70.,INSTR:1.},{OS:5.,GAIN:75.},{OS:6.,GAIN:80.,OUTPUT:70.},{OS:7.,GAIN:70.,TREBLE:60.},
          {OS:8.,GAIN:70.,TREBLE:60.},{OS:9.,GAIN:80.,OUTPUT:70.},{OS:10.,GAIN:70.,INSTR:1.},
          {OS:11.,GAIN:75.,TREBLE:60.},{OS:12.,GAIN:80.,OUTPUT:70.}]
    def test_registry(self):
        self.check_registry(b'KLONOS',['GAIN','TREBLE','OUTPUT','OS','INSTR'],'OVERDRIVE',workspace=False)
        self.assertEqual(self.c.lib_parameter_count(self.TYPE),5)
        self.c.lib_bound.restype=ct.c_float
        for p,(lo,hi,init) in enumerate([(0.,100.,30.),(0.,100.,50.),(0.,100.,50.),(0.,12.,0.),(0.,1.,0.)]):
            self.assertEqual([self.c.lib_bound(self.TYPE,p,i) for i in range(3)],[lo,hi,init],p)
    def test_block_equals_sample(self):
        for params in self.SETS:self.check_parity(params)
    def test_gain_raises_the_level(self):
        """A drive: more GAIN, more output (the clean path alone would stay quiet)."""
        x=sine(440,FS//2,.1)
        lo=rms(self.render(x,{GAIN:0.})[FS//4:])
        hi=rms(self.render(x,{GAIN:100.})[FS//4:])
        self.assertGreater(hi,lo)
    def test_halfband_modes_match_the_interpolation_level(self):
        """HB / HB4X / HB+AA clip at the full drive (the halfband up-filter halves the baseband,
        DC gain 1; x2 restores it), so their loudness matches the plain 2X interpolation: the same
        note at GAIN 50 comes out within ~0.5 dB of 2X, not 0.8-1.9 dB quieter as before the fix."""
        x=sine(440,FS,.2)
        base=rms(self.render(x,{GAIN:50.,OS:0.})[FS//4:])
        for m in (2.,3.,4.):
            r=rms(self.render(x,{GAIN:50.,OS:m})[FS//4:])
            self.assertGreater(r/base,0.94,m)   # within ~0.5 dB of 2X
            self.assertLess(r/base,1.06,m)
    def test_os_switch_changes_the_sound(self):
        """2X and 3X clip the same signal at different rates: not bit for bit."""
        x=sine(440,FS//2,.2)
        a=self.render(x,{GAIN:70.,OS:0.});b=self.render(x,{GAIN:70.,OS:1.})
        self.assertNotEqual(a,b)
    def test_every_os_mode_drives(self):
        """All thirteen OS modes (2X, 3X, HB, HB4X, HB+AA, AA2, AA3, AA4, A2t, A22, A3f, x2f, pw4) drive: a note
        at GAIN 70 comes out audible."""
        x=sine(440,FS,.2)
        for m in range(NOS):
            y=self.render(x,{GAIN:70.,OS:float(m)})[FS//4:]
            self.assertGreater(rms(y),.01,m)
    def test_os_modes_are_distinct(self):
        """The thirteen dirt paths are not bit for bit: each anti-aliasing differs from the others."""
        x=sine(440,FS//2,.2)
        outs=[self.render(x,{GAIN:70.,OS:float(m)}) for m in range(NOS)]
        for a in range(NOS):
            for b in range(a+1,NOS):
                self.assertNotEqual(outs[a],outs[b],(a,b))
    def test_aa_modes_alias_less_than_interpolation(self):
        """A 4-20 kHz sweep: the dirt path's clipping harmonics fold back below the sweep's floor.
        ADAA1 clips the segment mean, softening the harmonics that fold: HB+AA and AA2 leave less
        fold-back energy below 4 kHz than the plain-clipped 2X interpolation. (HB alone, with the
        plain clippers, leaves the most: its halfband up-filter's image rejection is marginal.)"""
        x=logsw(4000.,20000.,FS)
        fb=lambda m:foldback(self.render(x,{GAIN:90.,OS:float(m)})[FS//4:])
        self.assertLess(fb(4),fb(0))   # HB+AA
        self.assertLess(fb(5),fb(0))   # AA2
        self.assertLess(fb(12),fb(11)) # pw4 (fast ADAA4) aliases less than x2f (plain-clipped FIR)
    def test_instr_bass_voicing_keeps_the_lows(self):
        """BASS mode passes the lows clean around the dirt path: a 41 Hz note stays audible."""
        x=sine(41.2,FS,.3)
        y=self.render(x,{INSTR:1.,GAIN:80.})[FS//2:]
        self.assertGreater(tone(y,41.2)/.3,.5)
    def test_silence_stays_silence(self):
        for m in range(NOS):
            self.assertEqual(self.render([0.]*FS,{GAIN:100.,OS:float(m)}),[0.]*FS,m)
    def test_hot_input_stays_bounded(self):
        for m in range(NOS):
            y=self.render(noise(FS,a=4.),{GAIN:100.,TREBLE:100.,OUTPUT:100.,OS:float(m)})
            self.assertTrue(all(math.isfinite(v) and abs(v)<=12. for v in y),m)
if __name__=='__main__':unittest.main()