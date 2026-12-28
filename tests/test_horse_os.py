"""HORSE (11): the Golden Horse OD's OS switch (effects/drives klon, effects/common/centaur_os.h).
STOCK (0) is its original 48k path with ADAA1 -- bit for bit the dirt path of every release before
this option existed, and the default, so every older preset keeps its sound. x2f (1) and pw4 (2) are
KLONOS's FIR modes, folded into HORSE 2026-12-28 (the 2x polyphase 9-tap FIR pair, pre-add-folded
over a workspace ring, centaur_fir9_pair; x2f plain clippers, pw4 fast ADAA4 -- the four-sample
window); 3 = AA2 (N-times interpolation with ADAA1 -- the last interpolation substep lands on
t = 1 exactly, so the loop clips d directly, bit for bit), 4/5 = allpass_4x (the published Tonex
HIIR s2 lattice cascade 48->192->48 with plain clippers -- both switch positions, 2026-12-28:
AA4 and A22 replaced; the same dirt path at both), 6 = A3f (fast ADAA3);
7..10 are the oversampled modes (horse_os_fir.h / centaur_os.h): 7 = 2X_16 (halfband 15t FIR,
ADAA1), 8 = allpass_2x_AA (the published s1 allpass 48->96->48 with ADAA1 clippers, 2026-12-28:
replaces the 2X_96 FIR mode), 9 = 15X_32, 10 = 15X_64 (72 kHz, odd-N 33/63t -- 2fc/fs = 1/3
makes every 3rd tap an exact zero: chain A's center phase is a scaled delay, chain B skips its zero
taps, bit-exact vs the unfolded design), ADAA1 clippers -- proper FIR image rejection. The allpass
modes have no history rings; their state lives in the slot's modulation workspace (the allpass
states) or z[12..23] (allpass_2x_AA). The halfband modes (HB/HB4X/HB+AA), AA3 and A2t were removed
2026-12-28 to fit the module in the effect memory pool. Through the real registry and its block
entry (tests/new_effects_host.c). Host evidence only; the DSP cost measured on the pedal
(engine/load_costs.h frost_load_horse_os)."""
import ctypes as ct,math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
GAIN,TREBLE,OUTPUT,INSTR,OS=range(5)
NOS=11   # the OS switch is stepped 0..10 (STOCK, x2f/pw4, the AA modes, the four OSFIR modes)
def noise(n,a=.3,seed=1):
    out=[];s=seed
    for _ in range(n):s=(s*1103515245+12345)&0x7fffffff;out.append(a*(s/0x3fffffff-1.))
    return out
class HorseOsTests(Probe,unittest.TestCase):
    TYPE=11;NAME='horse_os'
    # one set per OS mode, for the parity checks (STOCK via the defaults)
    SETS=[{},{GAIN:80.},{OS:1.,GAIN:100.,TREBLE:80.,OUTPUT:70.},{INSTR:1.,GAIN:60.,OUTPUT:60.},
          {OS:2.,GAIN:70.,TREBLE:60.},{OS:3.,GAIN:80.,OUTPUT:70.},{OS:4.,GAIN:70.,INSTR:1.},
          {OS:5.,GAIN:75.},{OS:6.,GAIN:80.,OUTPUT:70.},{OS:7.,GAIN:70.,TREBLE:60.},
          {OS:8.,GAIN:80.,OUTPUT:70.},{OS:9.,GAIN:75.},{OS:10.,GAIN:70.,INSTR:1.}]
    def test_registry(self):
        self.check_registry(b'HORSE',['GAIN','TREBLE','OUTPUT','INSTR','OS'],'OVERDRIVE',workspace=True)
        self.assertEqual(self.c.lib_parameter_count(self.TYPE),5)
        self.c.lib_bound.restype=ct.c_float
        for p,(lo,hi,init) in enumerate([(0.,100.,30.),(0.,100.,50.),(0.,100.,50.),(0.,1.,0.),(0.,10.,0.)]):
            self.assertEqual([self.c.lib_bound(self.TYPE,p,i) for i in range(3)],[lo,hi,init],p)
    def test_block_equals_sample(self):
        for params in self.SETS:self.check_parity(params)
    def test_gain_raises_the_level(self):
        """A drive: more GAIN, more output (the clean path alone would stay quiet)."""
        x=sine(440,FS//2,.1)
        lo=rms(self.render(x,{GAIN:0.})[FS//4:])
        hi=rms(self.render(x,{GAIN:100.})[FS//4:])
        self.assertGreater(hi,lo)
    def test_stock_is_the_default_and_drives(self):
        """STOCK is the default (what every older preset loads) and drives: a note at GAIN 70 comes
        out audible without setting OS at all."""
        x=sine(440,FS,.2)
        y=self.render(x,{GAIN:70.})[FS//4:]
        self.assertGreater(rms(y),.01)
        self.assertEqual(self.render([0.]*FS,{GAIN:100.}),[0.]*FS)
    def test_every_os_mode_drives(self):
        """All eleven OS values (STOCK, x2f/pw4, the AA modes, the OSFIR modes) drive: a note at GAIN 70 comes out audible."""
        x=sine(440,FS,.2)
        for m in range(NOS):
            y=self.render(x,{GAIN:70.,OS:float(m)})[FS//4:]
            self.assertGreater(rms(y),.01,m)
    def test_os_modes_are_distinct(self):
        """The dirt paths are not bit for bit: STOCK and every oversampled mode differ -- except
        OS 4 and OS 5, which are the same allpass_4x path at both switch positions (2026-12-28:
        AA4 and A22 both replaced by allpass_4x)."""
        x=sine(440,FS//2,.2)
        outs=[self.render(x,{GAIN:70.,OS:float(m)}) for m in range(NOS)]
        for a in range(NOS):
            for b in range(a+1,NOS):
                if(a,b)==(4,5):continue
                self.assertNotEqual(outs[a],outs[b],(a,b))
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