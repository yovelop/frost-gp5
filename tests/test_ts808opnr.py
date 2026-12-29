"""TS808 OPNR (117): OpenRig's TS808 (askitcommv-bit/openrig-tonex-one, drive.rs sub-model 0) ported
operation for operation, through the real registry and its block entry (tests/new_effects_host.c).
Host evidence only; the DSP cost in load_costs.h is an estimate until the ARM emulator and the pedal
measure it -- the AA modes' costs likewise (load_budget.h frost_load_aa_delta)."""
import ctypes as ct,math,unittest
from new_effect_probe import FS,Probe,rms,sine,tone
DRIVE,TONE,LEVEL,BLEND,AA=range(5)
def noise(n,a=.3,seed=1):
    out=[];s=seed
    for _ in range(n):s=(s*1103515245+12345)&0x7fffffff;out.append(a*(s/0x3fffffff-1.))
    return out
def fast_tanh(x):
    """OpenRig's math.rs fast_tanh: the Pade curve, clamped at +/-2.5."""
    if x>2.5:return 1.0
    if x<-2.5:return -1.0
    x2=x*x
    return x*(27.0+x2)/(27.0+9.0*x2)
def fast_tanh_af(x):
    """The antiderivative of the clamped curve: x^2/18 + (4/3) ln((x^2+3)/3) within the rail,
    F(2.5) + (a-2.5) beyond (the rail is exactly +/-1; F(2.5)-2.5 = -0.65142943)."""
    a=abs(x)
    if a>=2.5:return a-0.65142943
    return x*x/18.0+(4.0/3.0)*math.log((x*x+3.0)/3.0)
def reference(x,params):
    """drive.rs sub-model 0, operation for operation (float64): the fixed one-pole HP (0.915) -> gain
    (1.8 + 18 * drive) -> fast_tanh -> clean blend (base 0.14, BLEND adds up to 0.75) -> tone LP
    (0.07 + 0.36 * tone) -> level (linear, up to 2.2x). The human knobs carry the same normalized
    values as OpenRig's p0..127 (drv_n = p * 0.01, lvl = p * 0.022, blend = p * 0.0075)."""
    p0,p1,p2,p3=params
    hp_a=0.915;lp_c=0.07+p1*0.01*0.36;gain=1.8+p0*0.01*18.0
    clean=0.14+p3*0.0075*(1.0-0.14)
    x1=y1=lp=0.0;out=[]
    for v in x:
        hp=hp_a*(y1+v-x1);x1=v;y1=hp
        wet=fast_tanh(hp*gain)
        mix=wet*(1.0-clean)+v*clean
        lp+=lp_c*(mix-lp)
        out.append(lp*p2*0.022)
    return out
def adaa_reference(v_seq):
    """ADAA1 of the clamped curve, exact: the segment average (F(x)-F(p))/(x-p) of every step.
    The kernel's closed form and its midpoint fallback approximate this; a tiny step across the
    rail is the only place they may differ, so the comparison stays loose."""
    prev=0.0;out=[]
    for x in v_seq:
        d=x-prev
        out.append(fast_tanh(x) if d==0.0 else (fast_tanh_af(x)-fast_tanh_af(prev))/d)
        prev=x
    return out
def corr(a,b):
    """The normalized correlation of two settled signals."""
    n=len(a);ma=sum(a)/n;mb=sum(b)/n
    sa=math.sqrt(sum((v-ma)**2 for v in a)/n);sb=math.sqrt(sum((v-mb)**2 for v in b)/n)
    return sum((x-ma)*(y-mb) for x,y in zip(a,b))/(n*sa*sb)
class Ts808OpnrTests(Probe,unittest.TestCase):
    TYPE=117;NAME='ts808opnr'
    SETS=[{},{DRIVE:100.,TONE:100.,LEVEL:100.,BLEND:100.},{DRIVE:0.,TONE:0.,LEVEL:0.,BLEND:0.},{DRIVE:50.,TONE:25.,LEVEL:80.,BLEND:40.},
          {DRIVE:80.,AA:1.},{DRIVE:80.,AA:2.},{DRIVE:80.,AA:3.},{DRIVE:100.,TONE:100.,LEVEL:100.,BLEND:0.,AA:1.},{AA:2.},{AA:3.}]
    def test_registry(self):
        self.check_registry(b'TS808',['DRIVE','TONE','LEVEL','BLEND','AA'],'OVERDRIVE',workspace=False)
        self.assertEqual(self.c.lib_parameter_count(self.TYPE),5)
        self.c.lib_bound.restype=ct.c_float
        for p,init in enumerate((33.,54.,57.,0.)):   # OpenRig's defaults [42,68,72,0] of 0..127, mapped
            self.assertEqual([self.c.lib_bound(self.TYPE,p,i) for i in range(3)],[0.,100.,init],p)
        self.assertEqual([self.c.lib_bound(self.TYPE,AA,i) for i in range(3)],[0.,3.,0.])   # AA: STOCK default
    def test_block_equals_sample(self):
        for params in self.SETS:self.check_parity(params)
    def test_matches_the_openrig_reference(self):
        """The port reproduces drive.rs sub-model 0 operation for operation (float32 against float64:
        a tight tolerance, the settled quarter). STOCK (AA 0) is the faithful path."""
        x=sine(440,FS,.15)
        for params in ({DRIVE:33.,TONE:54.,LEVEL:57.,BLEND:0.},{DRIVE:80.,TONE:20.,LEVEL:40.,BLEND:60.},{DRIVE:10.,TONE:90.,LEVEL:100.,BLEND:100.}):
            want=reference(x,[params.get(i,0.) for i in range(4)])
            got=self.render(x,params)
            n=FS//4
            self.assertLess(max(abs(a-b) for a,b in zip(want[n:],got[n:])),2e-4,params)
    def test_defaults_drive_mildly_and_stay_bounded(self):
        """At the defaults (OpenRig's [42,68,72,0] mapped) the effect drives mildly: the clipper is
        pushed, but the output stays well inside the rail."""
        y=self.render(sine(440,FS,.15),{})
        self.assertTrue(all(math.isfinite(v) and abs(v)<=2.5 for v in y[FS//4:]))
    def test_drive_adds_saturation(self):
        """The clipper is odd-symmetric: higher DRIVE grows the third harmonic of a 440 Hz note."""
        x=sine(440,2*FS,.15)
        def h3(params):
            y=self.render(x,params)[FS//2:]
            return tone(y,1320.)/max(tone(y,440.),1e-9)
        self.assertGreater(h3({DRIVE:90.}),h3({DRIVE:5.}))
    def test_tone_is_a_post_clipper_low_pass(self):
        """Higher TONE opens the low-pass after the clipper: the 5th harmonic (2200 Hz, well above
        the filter's corner) of a driven note grows against the fundamental."""
        x=sine(440,2*FS,.15)
        def top(params):
            y=self.render(x,params)[FS//2:]
            return tone(y,2200.)/max(tone(y,440.),1e-9)
        self.assertGreater(top({TONE:100.}),top({TONE:0.}))
    def test_blend_keeps_the_clean_guitar(self):
        """BLEND 0 keeps the model's 14 % clean share; BLEND 100 adds 75 % more -- the output moves
        toward the dry guitar (its correlation with the input grows)."""
        x=sine(440,FS,.15)
        c0=corr(self.render(x,{DRIVE:100.,BLEND:0.})[FS//4:],x[FS//4:])
        c1=corr(self.render(x,{DRIVE:100.,BLEND:100.})[FS//4:],x[FS//4:])
        self.assertGreater(c1,c0)
        self.assertGreater(c1,.8)
    def test_level_is_linear(self):
        """LEVEL scales the output linearly (lvl = knob * 0.022): 100 is twice 50."""
        x=sine(440,FS,.15)
        y50=rms(self.render(x,{LEVEL:50.})[FS//4:]);y100=rms(self.render(x,{LEVEL:100.})[FS//4:])
        self.assertAlmostEqual(y100/y50,2.,delta=2e-4)
    def test_level_zero_mutes(self):
        self.assertEqual(self.render(sine(440,FS,.15),{LEVEL:0.}),[0.]*FS)
    def test_silence_stays_silence(self):
        self.assertEqual(self.render([0.]*FS,{DRIVE:100.,LEVEL:100.}),[0.]*FS)
    def test_hot_input_stays_bounded(self):
        """The clipper saturates at +/-1 and the level at most 2.2x: a hot input stays bounded."""
        y=self.render(noise(FS,a=4.),{DRIVE:100.,TONE:100.,LEVEL:100.,BLEND:0.})
        self.assertTrue(all(math.isfinite(v) and abs(v)<=12. for v in y))
    def test_aa_modes_stay_bounded_and_change_the_sound(self):
        """Every AA mode keeps the bounded clipper's behaviour and changes the sound (the lattice
        shifts it, ADAA smooths it): a hot input stays bounded in all four modes."""
        x=noise(FS,a=4.)
        stock=self.render(x,{DRIVE:100.,TONE:100.,LEVEL:100.,BLEND:0.})
        for mode in (1.,2.,3.):
            y=self.render(x,{DRIVE:100.,TONE:100.,LEVEL:100.,BLEND:0.,AA:mode})
            self.assertTrue(all(math.isfinite(v) and abs(v)<=12. for v in y),mode)
            self.assertNotEqual(y[FS//4:],stock[FS//4:],mode)
    def test_adaa_is_the_segment_average_of_the_clip(self):
        """ADAA (AA 1) runs the same fast_tanh curve through ADAA1: its clipper output is the segment
        average of the clamped curve (float32 against the float64 exact average, loose tolerance:
        the kernel's closed form and its midpoint fallback approximate it)."""
        x=sine(440,2*FS,.25)
        gain=1.8+80.*0.01*18.0   # DRIVE 80: the clipper is pushed hard
        # the clipper's own input: run the HP in float64 exactly as the kernel does
        x1=y1=0.0;v_seq=[]
        for v in x:
            hp=0.915*(y1+v-x1);x1=v;y1=hp;v_seq.append(hp*gain)
        want=adaa_reference(v_seq)
        got=self.render(x,{DRIVE:80.,TONE:50.,LEVEL:57.,BLEND:0.,AA:1.})
        # the output passes the blend / LP / level: compare the clipper stage through LEVEL 50 and
        # a tone LP wide open -- simpler: compare the whole chain against the same chain with the
        # ADAA clip in Python.
        lp=0.0;out=[];lp_c=0.07+50.*0.01*0.36
        for v,w in zip(x,want):
            mix=w*(1.0-0.14)+v*0.14
            lp+=lp_c*(mix-lp)
            out.append(lp*57.*0.022)
        n=FS//2
        self.assertLess(max(abs(a-b) for a,b in zip(out[n:],got[n:])),2e-3)
    def test_adaa_tracks_the_stock_clip(self):
        """ADAA keeps the STOCK clip's behaviour: the same curve, only anti-aliased. The settled
        output stays close to STOCK's (the segment average of a smooth signal is the curve)."""
        x=sine(440,2*FS,.15)
        stock=self.render(x,{DRIVE:33.,TONE:54.,LEVEL:57.})[FS//2:]
        adaa=self.render(x,{DRIVE:33.,TONE:54.,LEVEL:57.,AA:1.})[FS//2:]
        # the segment average differs from the point clip where the curve bends (around the knee):
        # a few percent of the signal, but the same sound (the correlation holds).
        self.assertLess(rms([a-b for a,b in zip(stock,adaa)]),0.05*rms(stock))
        self.assertGreater(corr(stock,adaa),.99)
    def test_2x_lattice_keeps_the_signal(self):
        """2x and 2x+ADAA run the clip up the 96 kHz lattice: the sound stays a TS808 (close to
        STOCK's, the lattice being a near-unity interpolation) and stays bounded."""
        x=sine(440,2*FS,.15)
        stock=self.render(x,{DRIVE:80.,TONE:54.,LEVEL:57.})[FS//2:]
        for mode in (2.,3.):
            y=self.render(x,{DRIVE:80.,TONE:54.,LEVEL:57.,AA:mode})[FS//2:]
            self.assertTrue(all(math.isfinite(v) and abs(v)<=12. for v in y),mode)
            self.assertGreater(corr(stock,y),.9,mode)
            self.assertLess(rms(y),2.0*rms(stock),mode)
if __name__=='__main__':unittest.main()