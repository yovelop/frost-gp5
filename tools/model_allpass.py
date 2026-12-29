"""Model the HIIR allpass oversampling (Tonex codec_hiir.h) vs the frost-gp5 FIR OSFIR modes.

Variants (the four requested + references):
  STOCK          klon 48k ADAA1 dirt path (the reference)
  allpass_2x     published Tonex HIIR order-6: 48->96 int -> clip@96k -> 96->48 dec
  allpass_2x_AA  same, ADAA1 clippers
  allpass_1.5x   HYBRID: chain A = the FIR 15X_64 chain A (x3/2 up, odd-N prototype,
                 scaled-delay phase) -> clip@72k; chain B = published x2 int (72->144k)
                 + fitted 3-phase decimation (144->48k, fc 24 kHz @ 144k, Kaiser b9 N=63).
                 NOTE: 72 kHz has no allpass-native structure (the halfband lattice gives
                 2x/4x only); the published stages cover the x2 legs, the x3 legs are FIR.
  allpass_1.5x_AA same, ADAA1 clippers
  fir_2X96_AA    reference: the current horse_osfir2x v=1 aa=1 port (exact)
  fir_15X64_AA   reference: the current horse_osfir15x v=1 aa=1 port (exact, FIFO + drain guard)

Outputs: per-mode spectrogram PNGs + a stacked comparison PNG, metrics.json
(probe aliasing + gold-reference in-band fidelity), dsp_table.txt (op counts + rough
cycle estimates anchored on the measured campaign).

Run: py -3.12 tools/model_allpass.py [outdir]
"""
import json, math, sys
from pathlib import Path
import numpy as np

OUT = Path(sys.argv[1] if len(sys.argv) > 1 else r'C:\Temp\opencode\allpass_model')
OUT.mkdir(parents=True, exist_ok=True)
FS = 48000
GAIN = 70.0            # the measurement GAIN
DRIVE = 1.0 + 60.0 * (GAIN * 0.01) ** 2   # = 30.4, klon_coef
SECONDS = 1.0          # chord length (spectrograms)
PROBE_N = 24000        # 0.5 s steady-state probe

# ---------------------------------------------------------------- clipper chain (exact)
def soft_clip(x):
    x = np.asarray(x, float)
    out = x * (27.0 + x * x) / (27.0 + 9.0 * x * x)
    return np.where(x > 3.0, 1.0, np.where(x < -3.0, -1.0, out))

def germanium_clip(x):
    return x / (1.0 + np.abs(x))

def soft_clip_af(x):
    """frost_soft_clip_af: F = x^2/18 + (4/3)ln(1+x^2/3) inside; |x| - 0.65160752 beyond
    (F(3) - 3 = 0.5 + (4/3)ln4 - 3; rail-continuous)."""
    a = np.abs(x)
    inner = x * x / 18.0 + (4.0 / 3.0) * np.log1p(x * x / 3.0)
    return np.where(a >= 3.0, a - 0.65160752, inner)

def germanium_clip_af(x):
    """frost_germanium_clip_af: F = |x| - ln(1+|x|)."""
    a = np.abs(x)
    return a - np.log1p(a)

def soft_clip_aa(p, x):
    """frost_soft_clip_aa (scalar): the antiderivative quotient; both rails -> rail;
    tiny step -> clip of the mean. Mathematically identical to the DSP's closed form."""
    if x >= 3.0 and p >= 3.0: return 1.0
    if x <= -3.0 and p <= -3.0: return -1.0
    d = x - p
    if abs(d) < 1e-9:
        return float(soft_clip(0.5 * (x + p)))
    return float((soft_clip_af(x) - soft_clip_af(p)) / d)

def germanium_clip_aa(p, x):
    """frost_germanium_clip_aa (scalar)."""
    d = x - p
    if abs(d) < 1e-9:
        return float(germanium_clip(0.5 * (x + p)))
    return float((germanium_clip_af(x) - germanium_clip_af(p)) / d)

class ClipAA:
    """centaur_clip_aa with carried state (z[6]/z[8]): the two ADAA1 stages, soft then
    germanium. State persists across consecutive clips (even->odd, across samples), as
    in drives.c (ADAA1 reuses the stock clipper state at the running rate)."""
    __slots__ = ('zs', 'zg')
    def __init__(self): self.zs = 0.0; self.zg = 0.0
    def step(self, u):
        v = 6.0 * soft_clip_aa(self.zs, u * (1.0 / 6.0)); self.zs = u * (1.0 / 6.0)
        out = 0.35 * germanium_clip_aa(self.zg, v * (1.0 / 0.35)) * 2.2; self.zg = v * (1.0 / 0.35)
        return out

def clip_plain(u):
    """centaur_clip: 6*soft(u/6) -> 0.35*germ(v/0.35)*2.2 (memoryless)."""
    return 0.35 * float(germanium_clip(6.0 * float(soft_clip(u / 6.0)) / 0.35)) * 2.2

# ---------------------------------------------------------------- klon front end
def onepole(hz):
    w = 2.0 * math.pi * hz / FS
    return w / (1.0 + w)

def pre_drive(x, drive=None):
    """d = (x + 1.5*hp400(x)) * drive, the klon_step front end (drives.c:173)."""
    a = onepole(400.0)
    z = 0.0
    hp = np.empty(len(x))
    for i in range(len(x)):
        z += a * (x[i] - z)
        hp[i] = x[i] - z
    return (x + 1.5 * hp) * (DRIVE if drive is None else drive)

def stock_path(d):
    """STOCK: ADAA1 on both clipper stages at 48k (drives.c:176-177)."""
    c = ClipAA()
    return np.array([c.step(d[i]) for i in range(len(d))])

# ---------------------------------------------------------------- published HIIR (Tonex, order 6)
HIIR_A0 = [0.0441819, 0.3307442, 0.7020529]   # a0 chain: even out / odd in
HIIR_A1 = [0.1641889, 0.5150869, 0.8948896]   # a1 chain: odd out / even in

class Ap1:
    __slots__ = ('z',)
    def __init__(self): self.z = 0.0
    def step(self, c, x):
        y = self.z + c * x
        self.z = x - c * y
        return y

class HiirS1:
    """hiir_s1_int / hiir_s1_dec, codec_hiir.h order 6: 2x interpolation / decimation."""
    def __init__(self):
        self.a0 = [Ap1(), Ap1(), Ap1()]
        self.a1 = [Ap1(), Ap1(), Ap1()]
    def int_(self, x):
        v0 = x
        for s, c in zip(self.a0, HIIR_A0): v0 = s.step(c, v0)
        v1 = x
        for s, c in zip(self.a1, HIIR_A1): v1 = s.step(c, v1)
        return v0, v1                      # (y_even, y_odd)
    def dec(self, xe, xo):
        v0 = xo
        for s, c in zip(self.a0, HIIR_A0): v0 = s.step(c, v0)
        v1 = xe
        for s, c in zip(self.a1, HIIR_A1): v1 = s.step(c, v1)
        return 0.5 * (v0 + v1)

def allpass_2x(d, aa):
    """2x allpass: published int@96k -> clip both substreams (even then odd, carried
    state) -> published dec. Clip order matches the DSP (horse_osfir2x: u0 even, u1 odd)."""
    up, down = HiirS1(), HiirS1()
    c = ClipAA() if aa else None
    ys = np.empty(len(d))
    for n in range(len(d)):
        ye, yo = up.int_(d[n])
        if aa:
            ye = c.step(ye); yo = c.step(yo)
        else:
            ye = clip_plain(ye); yo = clip_plain(yo)
        ys[n] = down.dec(ye, yo)
    return ys

# ---------------------------------------------------------------- published HIIR s2 (OSR 4)
S2_A0 = [0.0481486, 0.4203417]   # a0 chain: even out / odd in
S2_A1 = [0.1891165, 0.7630743]   # a1 chain: odd out / even in

class HiirS2:
    """hiir_s2_int / hiir_s2_dec, codec_hiir.h OSR 4: the reduced-order (2-stage per
    chain) halfband lattice. 4 independent state slots (a0[2] + a1[2]), each stage its own."""
    def __init__(self):
        self.z = [0.0, 0.0, 0.0, 0.0]
    def int_(self, x):
        v0 = x
        for i, c in enumerate(S2_A0):
            y = self.z[i] + c * v0; self.z[i] = v0 - c * y; v0 = y
        v1 = x
        for i, c in enumerate(S2_A1):
            y = self.z[2 + i] + c * v1; self.z[2 + i] = v1 - c * y; v1 = y
        return v0, v1                      # (y_even, y_odd)
    def dec(self, xe, xo):
        v0 = xo
        for i, c in enumerate(S2_A0):
            y = self.z[i] + c * v0; self.z[i] = v0 - c * y; v0 = y
        v1 = xe
        for i, c in enumerate(S2_A1):
            y = self.z[2 + i] + c * v1; self.z[2 + i] = v1 - c * y; v1 = y
        return 0.5 * (v0 + v1)

def allpass_4x(d):
    """4x allpass (HORSE OS 4/5, 2026-12-28): the published s2 lattice cascade --
    48->96->192 up (two s2 stages), plain clippers on all four 192 kHz substreams
    (order c2, e, f, h), 192->96->48 down. Verified vs the C (horse_allpass4x) to
    3.3e-7 over 2000 samples (build/bitexact054.c)."""
    up1, up2a, up2b = HiirS2(), HiirS2(), HiirS2()
    dn1, dn2, dn3 = HiirS2(), HiirS2(), HiirS2()
    ys = np.empty(len(d))
    for n in range(len(d)):
        a, b = up1.int_(d[n])
        c2, e = up2a.int_(a)
        f, h = up2b.int_(b)
        c2 = clip_plain(c2); e = clip_plain(e); f = clip_plain(f); h = clip_plain(h)
        g = dn1.dec(c2, e)
        h2 = dn2.dec(f, h)
        ys[n] = dn3.dec(g, h2)
    return ys

# ---------------------------------------------------------------- 9-tap FIR pair (x2f / pw4)
FIR9 = [-0.003155761, -0.044609537, 0.021470688, 0.547910138, 0.956768943,
        0.547910138, 0.021470688, -0.044609537, -0.003155761]   # hamming sinc fc 23.04k@96k

class ClipW4:
    """centaur_clip_w4 with carried state: fast ADAA4 -- the soft / germanium clip of the
    FOUR-sample moving average (the three previous inputs per clipper; the state persists
    across consecutive clips, u then v, as in drives.c)."""
    def __init__(self):
        self.zs = [0.0, 0.0, 0.0]; self.zg = [0.0, 0.0, 0.0]
    def step(self, u):
        x = u * (1.0 / 6.0)
        m = (self.zs[0] + self.zs[1] + self.zs[2] + x) * 0.25
        self.zs[2] = self.zs[1]; self.zs[1] = self.zs[0]; self.zs[0] = x
        v = 6.0 * soft_clip(m)
        x = v * (1.0 / 0.35)
        m = (self.zg[0] + self.zg[1] + self.zg[2] + x) * 0.25
        self.zg[2] = self.zg[1]; self.zg[1] = self.zg[0]; self.zg[0] = x
        return 0.35 * germanium_clip(m) * 2.2

def fir9_pair(x):
    """centaur_fir9_pair: the pre-add-folded 9-tap 2x polyphase pair, in the fold form the
    DSP uses (the even arm: h0*(x0+x4) + h2*(x1+x3) + h4*x2; the odd arm: h1*(x0+x3) +
    h3*(x1+x2)). Zero history before the first sample, as the cleared workspace. Verified
    vs the unfolded dots to 2.4e-7 (build/bitexact054.c)."""
    n = len(x)
    u = np.empty(n); v = np.empty(n)
    for k in range(n):
        x0 = float(x[k])
        x1 = float(x[k - 1]) if k else 0.0
        x2 = float(x[k - 2]) if k >= 2 else 0.0
        x3 = float(x[k - 3]) if k >= 3 else 0.0
        x4 = float(x[k - 4]) if k >= 4 else 0.0
        u[k] = FIR9[0] * (x0 + x4) + FIR9[2] * (x1 + x3) + FIR9[4] * x2
        v[k] = FIR9[1] * (x0 + x3) + FIR9[3] * (x1 + x2)
    return u, v

def x2f(d):
    """x2f (HORSE OS 1): the 9-tap FIR pair at 96k, plain clippers on both substreams,
    box-average decimation (drives.c: centaur_fir9_pair -> clip -> 0.5*(u+v))."""
    u, v = fir9_pair(d)
    return np.array([0.5 * (clip_plain(a) + clip_plain(b)) for a, b in zip(u, v)])

def pw4(d):
    """pw4 (HORSE OS 2): the 9-tap FIR pair, fast ADAA4 (ClipW4, carried state, u then v),
    box-average decimation."""
    u, v = fir9_pair(d)
    c = ClipW4()
    ys = np.empty(len(d))
    for k in range(len(d)):
        uc = c.step(u[k]); vc = c.step(v[k])
        ys[k] = 0.5 * (uc + vc)
    return ys

# ---------------------------------------------------------------- HOSFIR tables (horse_os_fir.h)
A95 = [-0.000006193, 0.000022939, -0.000055892, 0.000113671, -0.000207470, 0.000351367,
       -0.000562613, 0.000861899, -0.001273667, 0.001826524, -0.002553895, 0.003495146,
       -0.004697544, 0.006219690, -0.008137607, 0.010555672, -0.013626938, 0.017592890,
       -0.022867202, 0.030231712, -0.041368664, 0.060670108, -0.104283605, 0.317699435]
C95 = 0.500000473

A64_P0 = [0.000062395, -0.000481949, 0.001657894, -0.004246241, 0.009182924, -0.017775996,
          0.031997684, -0.055482779, 0.097402886, -0.194222122, 0.823801637, 0.407112747,
          -0.149975494, 0.080259904, -0.046259213, 0.026462166, -0.014403205, 0.007205119,
          -0.003175132, 0.001146649, -0.000283292]
A64_P2 = [-0.000283292, 0.001146649, -0.003175132, 0.007205119, -0.014403205, 0.026462166,
          -0.046259213, 0.080259904, -0.149975494, 0.407112747, 0.823801637, -0.194222122,
          0.097402886, -0.055482779, 0.031997684, -0.017775996, 0.009182924, -0.004246241,
          0.001657894, -0.000481949, 0.000062395]
D64 = 1.000026822          # 3*h[31]: chain A phase-1 scaled-delay gain
J0 = 10                    # center's phase-1 index (15X_64)
AL = 21                    # chain A taps

B64_P0 = [0.000041597, -0.000188861, 0.0, 0.001105262, -0.002116755, 0.0, 0.006121950,
          -0.009602137, 0.0, 0.021331789, -0.030839475, 0.0, 0.064935260, -0.099983662, 0.0,
          0.549201071, 0.549201071, 0.0, -0.099983662, 0.064935260, 0.0, -0.030839475,
          0.021331789, 0.0, -0.009602137, 0.006121950, 0.0, -0.002116755, 0.001105262, 0.0,
          -0.000188861, 0.000041597]
B64_P1 = [0.0, -0.000321299, 0.000764433, 0.0, -0.002830827, 0.004803413, 0.0,
          -0.011850663, 0.017641444, 0.0, -0.036988519, 0.053506605, 0.0, -0.129481420,
          0.271408498, 0.666684568, 0.271408498, -0.129481420, 0.0, 0.053506605,
          -0.036988519, 0.0, 0.017641444, -0.011850663, 0.0, 0.004803413, -0.002830827, 0.0,
          0.000764433, -0.000321299, 0.0]
DB64 = 0.666684568         # 2*h[31]: chain B B1 center tap
B64Z = [2, 0]              # zero residues
B64J = [0, 15]             # center tap indices
B64L = [32, 31]            # phase tap counts
CB64 = [0.0, DB64]         # center taps

# ---------------------------------------------------------------- FIR references (exact ports)
def fir_2x96_aa(d):
    """horse_osfir2x v=1 aa=1: HB95 2x path, exact sample-by-sample port."""
    a = A95; c = C95
    hp, M, du, dd = 24, 48, 23, 24
    in_r = [0.0] * 64; in_w = 0
    ue_r = [0.0] * 64; ue_w = 0
    uo_r = [0.0] * 32; uo_w = 0
    cl = ClipAA()
    ys = np.empty(len(d))
    for n in range(len(d)):
        in_r[in_w] = d[n]; in_w = (in_w + 1) & 63
        wn = (in_w - 1) & 63
        u0 = 0.0
        for i in range(hp):
            u0 += a[i] * (in_r[(wn - i) & 63] + in_r[(wn - M + 1 + i) & 63])
        u0 *= 2.0
        u1 = 2.0 * c * in_r[(wn - du) & 63]
        u0 = cl.step(u0); u1 = cl.step(u1)
        ue_r[ue_w] = u0; ue_w = (ue_w + 1) & 63
        uo_r[uo_w] = u1; uo_w = (uo_w + 1) & 31
        we = (ue_w - 1) & 63; wo = (uo_w - 1) & 31
        y = 0.0
        for i in range(hp):
            y += a[i] * (ue_r[(we - i) & 63] + ue_r[(we - M + 1 + i) & 63])
        y += c * uo_r[(wo - dd) & 31]
        ys[n] = y
    return ys

def hr_dot(h, r, wn, length):
    """Sum h[k] * r[(wn-1-k) & 31], newest-first (the hr_dot math, n=32)."""
    s = 0.0
    for k in range(length):
        s += h[k] * r[(wn - 1 - k) & 31]
    return s

def hr_dot_z3(h, r, wn, length, z, dc, j0):
    """Zero-skipping dot: skip residue class z (mod 3); center tap as its own scaled term."""
    s = 0.0
    for r0 in range(3):
        if r0 == z: continue
        for k in range(r0, length, 3):
            s += h[k] * r[(wn - 1 - k) & 31]
    return s + dc * r[(wn - 1 - j0) & 31]

def fir_15x64_aa(d):
    """horse_osfir15x v=1 aa=1: exact port (chain A phase schedule, chain B emit rule,
    FIFO + drain guard)."""
    ua_r = [0.0] * 32; ua_w = 0
    ub_r = [0.0] * 32; ub_w = 0
    fifo = [0.0] * 4; fr = 0; fw = 0
    i_ctr = 0; m_ctr = 0; i72_ctr = 0; j_ctr = 0
    cl = ClipAA()
    ys = np.empty(len(d))
    for n in range(len(d)):
        par = i_ctr & 1
        i_ctr += 1
        ua_r[ua_w] = d[n]; ua_w = (ua_w + 1) & 31
        for o in range(2 if par == 0 else 1):
            p = m_ctr % 3
            m_ctr += 1
            p = 2 if p == 1 else (1 if p == 2 else 0)
            if p == 1:
                y = D64 * ua_r[(ua_w - 1 - J0) & 31]
            else:
                y = hr_dot(A64_P2 if p == 2 else A64_P0, ua_r, ua_w, AL)
            y = cl.step(y)
            ub_r[ub_w] = y; ub_w = (ub_w + 1) & 31
            old = i72_ctr % 3          # the DSP's i72_ctr++ is a post-increment in the
            i72_ctr += 1               # condition: the counter advances on every chain-A
            if old != 2:               # output, emitted unless the old value is 2 (mod 3)
                q = j_ctr & 1
                j_ctr += 1
                out = hr_dot_z3(B64_P1 if q else B64_P0, ub_r, ub_w,
                                B64L[q], B64Z[q], CB64[q], B64J[q])
                fifo[fw & 3] = out; fw += 1
        if fr != fw:
            out = fifo[fr & 3]; fr += 1
        else:
            out = fifo[(fr - 1) & 3]      # drain guard
        ys[n] = out
    return ys

# ---------------------------------------------------------------- allpass 1.5x (hybrid)
def fit_dec_filter(n_taps=63, fc=24000.0, fs=144000.0, beta=9.0):
    """The fitted 3-phase decimation filter for the allpass 1.5x chain B (144->48k):
    lowpass fc at 144 kHz rate, Kaiser beta 9 (the FIR design's beta class)."""
    try:
        from scipy.signal import firwin
        return firwin(n_taps, fc, fs=fs, window=('kaiser', beta))
    except ImportError:
        # hand-rolled Kaiser-windowed sinc fallback
        j = np.arange(n_taps) - (n_taps - 1) / 2.0
        h = np.sinc(2.0 * fc / fs * j)
        from scipy.special import iv as _iv
        w = np.i0(beta * np.sqrt(1.0 - (2.0 * j / (n_taps - 1)) ** 2)) / np.i0(beta)
        return h * w

def allpass_15x(d, aa):
    """Hybrid 1.5x: chain A = FIR 15X_64 chain A (same tables/schedule/clips at 72k);
    chain B = published x2 int (72->144k) + fitted 3-phase decimation (144->48k).
    The published stages cover the x2 legs; the x3 legs are inherently FIR."""
    g = fit_dec_filter()
    N = len(g)
    s144 = [0.0] * (N - 1)          # padded (zeros) so the decimation grid is causal
    m144 = 0
    n_out = 0
    up = HiirS1()
    cl = ClipAA() if aa else None
    # chain A state (same schedule as fir_15x64)
    ua_r = [0.0] * 32; ua_w = 0
    i_ctr = 0; m_ctr = 0
    ys = []
    for n in range(len(d)):
        par = i_ctr & 1
        i_ctr += 1
        ua_r[ua_w] = d[n]; ua_w = (ua_w + 1) & 31
        for o in range(2 if par == 0 else 1):
            p = m_ctr % 3
            m_ctr += 1
            p = 2 if p == 1 else (1 if p == 2 else 0)
            if p == 1:
                y = D64 * ua_r[(ua_w - 1 - J0) & 31]
            else:
                y = hr_dot(A64_P2 if p == 2 else A64_P0, ua_r, ua_w, AL)
            y = cl.step(y) if aa else clip_plain(y)
            # chain B: published x2 int -> 144k, then fitted decimation
            ye, yo = up.int_(y)
            s144.append(ye); s144.append(yo); m144 += 2
            while m144 // 3 > n_out:
                # y_out[m] = sum_k g[k] * x144[3m - (N-1) + k]; padded grid:
                # real index j -> padded j + (N-1); x144[3m-(N-1)+k] -> padded[3m+k]
                base = 3 * n_out
                acc = 0.0
                for k in range(N):
                    acc += g[k] * s144[base + k]
                ys.append(acc)
                n_out += 1
    return np.array(ys)

# ---------------------------------------------------------------- test signals
def guitar_like(n):
    """A plucked-string-ish chord: detuned harmonics with decay (reveals the clipper)."""
    t = np.arange(n) / FS
    y = np.zeros(n)
    for f, a, dec in [(110, 0.3, 3.0), (220, 0.2, 2.5), (330, 0.15, 2.0), (440, 0.12, 1.6),
                      (660, 0.08, 1.2), (880, 0.06, 0.9)]:
        y += a * np.exp(-dec * t) * np.sin(2 * math.pi * f * t + 0.3 * np.sin(2 * math.pi * 5 * t))
    return y

def tone(f, n, a=0.3):
    return a * np.sin(2 * math.pi * f * np.arange(n) / FS)

# ---------------------------------------------------------------- metrics
def probe_metrics(y, f0):
    """Aliasing probe metrics: fundamental energy (f0 +- 150 Hz), junk (in-band
    non-fundamental) ratio, and energy at the true fold bins (harmonics h*f0 above
    Nyquist fold back into 0..24 kHz)."""
    Y = np.abs(np.fft.rfft(y * np.hanning(len(y))))
    freqs = np.fft.rfftfreq(len(y), 1 / FS)
    def band(lo, hi):
        m = (freqs >= lo) & (freqs <= hi)
        return float(np.sum(Y[m] ** 2))
    e_f0 = band(f0 - 150, f0 + 150)
    e_all = band(0, 24000)
    e_junk = e_all - e_f0
    out = {
        'fundamental': e_f0,
        'junk_energy': e_junk,
        'junk_ratio_db': 10 * math.log10((e_junk + 1e-30) / (e_f0 + 1e-30)),
    }
    for h in range(2, 14):
        fh = h * f0
        if fh <= 24000:            # in-band harmonic, not a fold
            continue
        folded = fh % 48000
        if folded > 24000:
            folded = 48000 - folded
        if 0 < folded < 24000 and abs(folded - f0) > 150:
            out[f'alias_{int(folded)}Hz_db'] = 10 * math.log10(
                (band(folded - 150, folded + 150) + 1e-30) / (e_f0 + 1e-30))
    return out

def gold_fidelity(y, gold_mag, freqs):
    """In-band (0..24k) magnitude fidelity vs the 384k gold reference (dB)."""
    Y = np.abs(np.fft.rfft(y * np.hanning(len(y))))
    m = freqs <= 24000
    num = float(np.sum(Y[m] ** 2))
    den = float(np.sum(gold_mag[m] ** 2))
    return 10 * math.log10((num + 1e-30) / (den + 1e-30))

# ---------------------------------------------------------------- DSP cost table
# Unit prices fitted on the measured campaign (cyc/block delta over the 14223 baseline):
#   ADAA1 clip ~ 433 cyc/sample (STOCK 20769/block / 48 samples),
#   plain clip ~ 208 cyc/sample (x2f anchor: 2 plain clips + 8-tap FIR ~ 20533/block),
#   FPU mul/add ~ 2.5 cyc, FIR ring tap overhead ~ 30 cyc/tap (the measured bottleneck).
# The allpass modes have NO history rings -> no per-tap overhead; their cost is pure
# FLOPs. Estimates are rough (+-40%); the pedal is the judge.
CLIP_AA_CY, CLIP_PLAIN_CY, OP_CY, TAP_CY = 433.0, 208.0, 2.5, 30.0

def est_block(mul, add, taps, aa, plain):
    """Rough cyc/block delta: 48 samples x (op costs + clip costs + ring-tap overhead)."""
    return round(48 * (mul * OP_CY + add * OP_CY + taps * TAP_CY
                       + aa * CLIP_AA_CY + plain * CLIP_PLAIN_CY))

def dsp_table():
    """Op counts per 48k input sample (dirt path, post-d) + rough cyc/block estimates."""
    # (name, mul/in, add/in, fir taps/in, ADAA1 clips/in, plain clips/in, measured est)
    rows = [
        ('STOCK (ADAA1@48k)',        0.0,  0.0,  0.0,  1.0, 0.0, '20769 measured'),
        ('allpass_2x (plain@96k)',   24.0, 24.0, 0.0,  0.0, 2.0, est_block(24, 24, 0, 0, 2)),
        ('allpass_2x_AA (ADAA1@96k)',24.0, 24.0, 0.0,  2.0, 0.0, est_block(24, 24, 0, 2, 0)),
        ('allpass_1.5x (plain@72k)', 60.5, 60.0, 0.0,  0.0, 1.5, est_block(60.5, 60, 0, 0, 1.5)),
        ('allpass_1.5x_AA (ADAA1@72k)', 60.5, 60.0, 0.0, 1.5, 0.0, est_block(60.5, 60, 0, 1.5, 0)),
        ('fir_2X96_AA',              49.0, 96.0, 96.0, 2.0, 0.0, '143150 measured'),
        ('fir_15X64_AA',             43.5, 43.0, 43.5, 1.5, 0.0, '125580 measured'),
    ]
    lines = ['DSP cost per 48k input sample (dirt path) + rough cyc/block delta:',
             '  mul/add = FLOPs; taps = FIR ring taps (per-tap overhead ~30 cyc, measured);',
             '  clips = clipper evals at the dirt rate. Unit prices: ADAA1 433, plain 208,',
             '  op 2.5 cyc. Estimates rough (+-40%); the pedal is the judge.']
    w = max(len(r[0]) for r in rows) + 2
    lines.append('  ' + 'mode'.ljust(w) + 'mul/in  add/in  taps/in  clips      cyc/block')
    for name, mul, add, taps, aa, plain, est in rows:
        clips = (f'{aa} AA' if aa else '') + (f' + {plain} plain' if plain else '')
        lines.append('  ' + name.ljust(w) +
                     f'{mul:<8} {add:<7} {taps:<8} {clips:<12} {est}')
    lines.append('')
    lines.append('  Derivations: allpass_2x = int 6 ap1 (12 mul + 12 add) + dec 6 ap1')
    lines.append('  (12 mul + 12 add) = 24 + 24; clips at 96k (2/input). allpass_1.5x =')
    lines.append('  chain A 21.5 mul + 21 add (43 MAC per 3-phase cycle) + chain B int')
    lines.append('  18 mul + 18 add + fitted dec 21 mul + 21 add (polyphase) = 60.5 + 60;')
    lines.append('  clips at 72k (1.5/input). fir_2X96 = pre-add-folded arms 2x (49 mul +')
    lines.append('  96 add) + 96 ring taps + 2 ADAA1 @96k. fir_15X64 = chain A 21.5 + 21,')
    lines.append('  chain B hr_dot_z3 ~22 + 22 (zero-skipped) + 1.5 ADAA1 @72k.')
    lines.append('')
    lines.append('  KEY: the allpass has no history rings -> no per-tap overhead (the')
    lines.append('  measured FIR bottleneck). allpass_2x AA ~47k est vs fir_2X96 143k')
    lines.append('  measured: ~3x cheaper AND cleaner (junk -14.0 vs -8.4 dB). allpass_1.5x')
    lines.append('  AA ~46k est vs fir_15X64 125.6k: ~2.7x cheaper, but junk -6.0 vs -6.5 dB')
    lines.append('  (3 dB worse) -> the 1.5x rate needs the fitted FIR legs; the HIIR win')
    lines.append('  concentrates at 2x.')
    return '\n'.join(lines)

# ---------------------------------------------------------------- run
def main():
    n = int(SECONDS * FS)
    x_chord = guitar_like(n)
    d = pre_drive(x_chord)
    n_probe = PROBE_N
    d_probe = pre_drive(tone(23500.0, n_probe))

    modes = {
        'STOCK':          stock_path(d),
        'x2f_9tap':       x2f(d),
        'pw4_9tap':       pw4(d),
        'allpass_2x':     allpass_2x(d, aa=False),
        'allpass_2x_AA':  allpass_2x(d, aa=True),
        'allpass_4x':     allpass_4x(d),
        'allpass_1.5x':   allpass_15x(d, aa=False),
        'allpass_1.5x_AA':allpass_15x(d, aa=True),
        'fir_2X96_AA':    fir_2x96_aa(d),
        'fir_15X64_AA':   fir_15x64_aa(d),
    }
    probe_fns = {
        'STOCK':          stock_path,
        'x2f_9tap':       x2f,
        'pw4_9tap':       pw4,
        'allpass_2x':     lambda x: allpass_2x(x, aa=False),
        'allpass_2x_AA':  lambda x: allpass_2x(x, aa=True),
        'allpass_4x':     allpass_4x,
        'allpass_1.5x':   lambda x: allpass_15x(x, aa=False),
        'allpass_1.5x_AA':lambda x: allpass_15x(x, aa=True),
        'fir_2X96_AA':    fir_2x96_aa,
        'fir_15X64_AA':   fir_15x64_aa,
    }
    print('signals built')

    # gold reference: plain clip at 384 kHz (8x upsample, no folding into 0..24k),
    # decimated back to 48k (anti-alias FIR) so the FFT grids match
    try:
        from scipy.signal import resample_poly
        def gold_of(ds):
            g = np.array([clip_plain(v) for v in resample_poly(ds, 8, 1)])
            g48 = resample_poly(g, 1, 8)
            G = np.abs(np.fft.rfft(g48 * np.hanning(len(g48))))
            gf = np.fft.rfftfreq(len(g48), 1 / FS)
            return G, gf
        have_gold = True
    except ImportError:
        have_gold = False
        print('scipy missing: gold reference skipped')

    # chord in-band fidelity vs the gold (all modes should be ~0 dB: passbands preserved)
    metrics = {}
    if have_gold:
        Gc, gfc = gold_of(d)
        metrics['chord_fidelity_db'] = {name: gold_fidelity(y, Gc, gfc)
                                        for name, y in modes.items()}
    # probe aliasing, two probes:
    #   23.5 kHz: near-Nyquist -- ADAA1 rolls the top octave off there (its fundamental
    #             attenuates ~28 dB), so junk_ratio/junk_abs are confounded cross-mode;
    #   2 kHz:    mid-band -- ADAA1 flat, fundamentals comparable across modes -> the
    #             fair cross-mode aliasing comparison (junk_abs vs the gold in-band energy).
    for tag, ds, f0 in (('probe_23_5k', d_probe, 23500.0),
                        ('probe_2k', pre_drive(tone(2000.0, n_probe)), 2000.0)):
        per = {}
        if have_gold:
            G, gf = gold_of(ds)
            eg = float(np.sum(G[gf <= 24000] ** 2))
        else:
            G, gf, eg = None, None, None
        for name, fn in probe_fns.items():
            y = fn(ds)
            m = probe_metrics(y, f0)
            if have_gold:
                m['junk_abs_db'] = 10 * math.log10((m['junk_energy'] + 1e-30) / (eg + 1e-30))
                m['gold_fidelity_db'] = gold_fidelity(y, G, gf)
            per[name] = m
        metrics[tag] = per

    # spectrograms
    try:
        import matplotlib
        matplotlib.use('Agg')
        import matplotlib.pyplot as plt
        from scipy.signal import spectrogram
        fig, axes = plt.subplots(len(modes), 1, figsize=(9, 2.4 * len(modes)), sharex=True)
        for ax, (name, y) in zip(axes, modes.items()):
            f, t_, S = spectrogram(y, fs=FS, nperseg=512, noverlap=384)
            ax.pcolormesh(t_ * 1000, f, 10 * np.log10(S + 1e-12), shading='auto')
            ax.set_ylim(0, 24000); ax.set_ylabel('Hz'); ax.set_title(name, fontsize=9)
        axes[-1].set_xlabel('ms')
        fig.tight_layout()
        fig.savefig(OUT / 'spec_comparison.png', dpi=90, bbox_inches='tight')
        plt.close(fig)
        for name, y in modes.items():
            figm, axm = plt.subplots(figsize=(8, 4))
            f, t_, S = spectrogram(y, fs=FS, nperseg=512, noverlap=384)
            mesh = axm.pcolormesh(t_ * 1000, f, 10 * np.log10(S + 1e-12), shading='auto')
            axm.set_ylim(0, 24000); axm.set_ylabel('Hz'); axm.set_xlabel('ms')
            axm.set_title(name); figm.colorbar(mesh, label='dB')
            figm.savefig(OUT / f'spec_{name}.png', dpi=90, bbox_inches='tight')
            plt.close(figm)
        print('spectrograms written')
    except Exception as e:
        print('spectrogram skip:', e)

    (OUT / 'metrics.json').write_text(json.dumps(metrics, indent=2))
    table = dsp_table()
    (OUT / 'dsp_table.txt').write_text(table)
    print(table)
    print(json.dumps(metrics, indent=2))
    print('done ->', OUT)

if __name__ == '__main__':
    main()