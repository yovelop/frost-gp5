"""KLONOS (117): the oversampled Centaur -- the Klon Centaur's topology with the dirt path at 2x or 3x
the sample rate instead of ADAA (effects/klonos). Through the real registry and its block entry
(tests/new_effects_host.c). Host evidence only; the DSP cost in load_costs.h is an estimate until the
pedal measures it."""
import ctypes as ct,math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
GAIN,TREBLE,OUTPUT,OS,INSTR=range(5)
def noise(n,a=.3,seed=1):
    out=[];s=seed
    for _ in range(n):s=(s*1103515245+12345)&0x7fffffff;out.append(a*(s/0x3fffffff-1.))
    return out
class KlonOsTests(Probe,unittest.TestCase):
    TYPE=117;NAME='klonos'
    SETS=[{},{GAIN:80.},{OS:1.,GAIN:100.,TREBLE:80.,OUTPUT:70.},{INSTR:1.,GAIN:60.,OUTPUT:60.},{GAIN:0.,TREBLE:0.,OUTPUT:0.,OS:1.,INSTR:1.}]
    def test_registry(self):
        self.check_registry(b'KLONOS',['GAIN','TREBLE','OUTPUT','OS','INSTR'],'OVERDRIVE',workspace=False)
        self.assertEqual(self.c.lib_parameter_count(self.TYPE),5)
        self.c.lib_bound.restype=ct.c_float
        for p,(lo,hi,init) in enumerate([(0.,100.,30.),(0.,100.,50.),(0.,100.,50.),(0.,1.,0.),(0.,1.,0.)]):
            self.assertEqual([self.c.lib_bound(self.TYPE,p,i) for i in range(3)],[lo,hi,init],p)
    def test_block_equals_sample(self):
        for params in self.SETS:self.check_parity(params)
    def test_gain_raises_the_level(self):
        """A drive: more GAIN, more output (the clean path alone would stay quiet)."""
        x=sine(440,FS//2,.1)
        lo=rms(self.render(x,{GAIN:0.})[FS//4:])
        hi=rms(self.render(x,{GAIN:100.})[FS//4:])
        self.assertGreater(hi,lo)
    def test_os_switch_changes_the_sound(self):
        """2X and 3X clip the same signal at different rates: not bit for bit."""
        x=sine(440,FS//2,.2)
        a=self.render(x,{GAIN:70.,OS:0.});b=self.render(x,{GAIN:70.,OS:1.})
        self.assertNotEqual(a,b)
    def test_instr_bass_voicing_keeps_the_lows(self):
        """BASS mode passes the lows clean around the dirt path: a 41 Hz note stays audible."""
        x=sine(41.2,FS,.3)
        y=self.render(x,{INSTR:1.,GAIN:80.})[FS//2:]
        self.assertGreater(tone(y,41.2)/.3,.5)
    def test_silence_stays_silence(self):
        self.assertEqual(self.render([0.]*FS,{GAIN:100.,OS:1.}),[0.]*FS)
    def test_hot_input_stays_bounded(self):
        y=self.render(noise(FS,a=4.),{GAIN:100.,TREBLE:100.,OUTPUT:100.,OS:1.})
        self.assertTrue(all(math.isfinite(v) and abs(v)<=12. for v in y))
if __name__=='__main__':unittest.main()