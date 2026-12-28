"""HORSE (11): the Golden Horse OD's OS switch (effects/drives klon, effects/common/centaur_os.h).
STOCK (0) is its original 48k path with ADAA1 -- bit for bit the dirt path of every release before
this option existed, and the default, so every older preset keeps its sound. x2f (1) and pw4 (2) are
KLONOS's FIR modes, folded into HORSE 2026-12-28 (the 2x polyphase 8-tap FIR pair, pre-add-folded
over a ring buffer, centaur_fir8_pair; x2f plain clippers, pw4 fast ADAA4 -- the four-sample window);
3..11 are the centaur modes (HB/HB4X halfband, HB+AA/AA2/AA3/AA4 ADAA1, A2t/A22 ADAA2 true,
A3f fast ADAA3 -- the old 2X/3X slots carried them before; the last interpolation substep of every
N-times mode lands on t = 1 exactly, so the loops clip d directly, bit for bit);
12..15 are the OSFIR polyphase-FIR oversampling modes (effects/common/horse_os_fir.h): 2X_16 / 2X_96
(96 kHz, halfband 15/95t over ring buffers), 15X_32 / 15X_64 (72 kHz, odd-N 33/63t -- 2fc/fs = 1/3
makes every 3rd tap an exact zero: chain A's center phase is a scaled delay, chain B skips its zero
taps, bit-exact vs the unfolded design), ADAA1 clippers --
proper FIR image rejection. Their state lives in the slot's modulation workspace. Through the real
registry and its block entry (tests/new_effects_host.c). Host evidence only; the DSP cost in
load_costs.h is an estimate until the pedal measures it."""
import ctypes as ct,math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
GAIN,TREBLE,OUTPUT,INSTR,OS=range(5)
NOS=16   # the OS switch is stepped 0..15 (STOCK, x2f/pw4, the centaur modes, the four OSFIR modes)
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
          {OS:8.,GAIN:70.,TREBLE:60.},{OS:9.,GAIN:80.,OUTPUT:70.},{OS:10.,GAIN:70.,INSTR:1.},
          {OS:11.,GAIN:70.,TREBLE:60.},{OS:12.,GAIN:70.,TREBLE:60.},{OS:13.,GAIN:80.,OUTPUT:70.},
          {OS:14.,GAIN:75.},{OS:15.,GAIN:70.,INSTR:1.}]
    def test_registry(self):
        self.check_registry(b'HORSE',['GAIN','TREBLE','OUTPUT','INSTR','OS'],'OVERDRIVE',workspace=True)
        self.assertEqual(self.c.lib_parameter_count(self.TYPE),5)
        self.c.lib_bound.restype=ct.c_float
        for p,(lo,hi,init) in enumerate([(0.,100.,30.),(0.,100.,50.),(0.,100.,50.),(0.,1.,0.),(0.,15.,0.)]):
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
        """All sixteen OS values (STOCK, x2f/pw4, the centaur modes, the OSFIR modes) drive: a note at GAIN 70 comes out audible."""
        x=sine(440,FS,.2)
        for m in range(NOS):
            y=self.render(x,{GAIN:70.,OS:float(m)})[FS//4:]
            self.assertGreater(rms(y),.01,m)
    def test_os_modes_are_distinct(self):
        """The sixteen dirt paths are not bit for bit: STOCK and every oversampled mode differ."""
        x=sine(440,FS//2,.2)
        outs=[self.render(x,{GAIN:70.,OS:float(m)}) for m in range(NOS)]
        for a in range(NOS):
            for b in range(a+1,NOS):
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