"""Design the 9-tap interpolation filter for the x2f/pw4 pre-add-folded pair (replacing the
8-tap centaur_fir8_pair), verify the fold == the unfolded dots, and compare the response
against the 8-tap. The 9-tap is odd-N: the even polyphase arm folds to two symmetric pairs
plus the lone center tap (h0*(x0+x4) + h2*(x1+x3) + h4*x2), the odd arm to two pairs
(h1*(x0+x3) + h3*(x1+x2)) -- 5 muls + 6 adds, the same op budget as the 8-tap fold
(4 muls + 7 adds), with the lone-center tap.

A windowed sinc at fc = pi/2 and odd N (center at integer 4) has sinc zeros at k = 0,2,6,8
(sinc(+-1) = sinc(+-2) = 0) -> degenerate; fc = 0.24*fs (23.04 kHz) avoids them (sinc(0.48*(k-4))
nonzero at k = 0,2,6,8) and keeps the hamming sidelobes (~-43 dB) across the 2x image band
(24..48 kHz at the 96 kHz rate). The 8-tap's perfect null at fs/2 is a structural even-length
symmetry the 9-tap lacks; the sidelobes are comparable. Passband 0..23 kHz (the guitar band;
the 8-tap's 23..24 kHz preservation is marginal).

Run: py -3.14 tools/design_fir9.py
"""
import math
import numpy as np

FS = 96000
FC = 23040.0                     # 0.24 * fs: avoids the sinc zeros at k = 0,2,6,8
N = 9
h = np.empty(N)
for k in range(N):
    x = 2.0 * (FC / FS) * (k - (N - 1) / 2.0)     # = 0.48*(k-4)
    sinc = 1.0 if abs(x) < 1e-12 else math.sin(math.pi * x) / (math.pi * x)
    hamm = 0.54 - 0.46 * math.cos(2.0 * math.pi * k / (N - 1))
    h[k] = sinc * hamm
s = float(h.sum())
h = h * (2.0 / s)              # interpolation gain: sum ~ 2 (zero-stuffing halves the level)
print('h =', [round(float(v), 9) for v in h])
print('sum =', round(float(h.sum()), 9), ' symmetry err =',
      round(float(np.max(np.abs(h - h[::-1]))), 12))

P9, Q9, C9 = float(h[0]), float(h[2]), float(h[4])
R9, T9 = float(h[1]), float(h[3])

# ---- fold vs unfolded dots on random data ----
rng = np.random.default_rng(7)
x = rng.standard_normal(4000)
# unfolded: even arm u[n] = h0*x[n] + h2*x[n-1] + h4*x[n-2] + h6*x[n-3] + h8*x[n-4];
#           odd arm  v[n] = h1*x[n] + h3*x[n-1] + h5*x[n-2] + h7*x[n-3]
u_ref = np.array([h[0]*x[n] + h[2]*x[n-1] + h[4]*x[n-2] + h[6]*x[n-3] + h[8]*x[n-4]
                  for n in range(4, len(x))])
v_ref = np.array([h[1]*x[n] + h[3]*x[n-1] + h[5]*x[n-2] + h[7]*x[n-3]
                  for n in range(3, len(x))])
# folded (the DSP form): x0=x[n], x1=x[n-1], x2=x[n-2], x3=x[n-3], x4=x[n-4];
# u = P9*(x0+x4) + Q9*(x1+x3) + C9*x2 ; v = R9*(x0+x3) + T9*(x1+x2)
u_f = np.array([P9*(x[n]+x[n-4]) + Q9*(x[n-1]+x[n-3]) + C9*x[n-2] for n in range(4, len(x))])
v_f = np.array([R9*(x[n]+x[n-3]) + T9*(x[n-1]+x[n-2]) for n in range(4, len(x))])
print('fold max diff u:', round(float(np.max(np.abs(u_f - u_ref))), 12),
      ' v:', round(float(np.max(np.abs(v_f - v_ref[1:]))), 12))

# ---- response comparison vs the 8-tap ----
h8 = [-0.010289329, -0.045591062, 0.192775618, 0.859303018,
      0.859303018, 0.192775618, -0.045591062, -0.010289329]
def resp(hh, f):
    H = sum(hh[k]*np.exp(-2j*math.pi*f*k/FS) for k in range(len(hh)))
    return abs(H)
for f in (1000.0, 20000.0, 23000.0, 24000.0, 26000.0, 30000.0, 40000.0, 48000.0):
    print(f'  f={int(f):6d}  9-tap {20*math.log10(resp(h,f)+1e-15):7.1f} dB   '
          f'8-tap {20*math.log10(resp(h8,f)+1e-15):7.1f} dB')

# ---- the C constants for centaur_os.h ----
print()
print(f'#define FROST_CENTAUR_P9_A ({P9:.9f}f)   /* h0: the (x0+x4) pair */')
print(f'#define FROST_CENTAUR_P9_B ({Q9:.9f}f)   /* h2: the (x1+x3) pair */')
print(f'#define FROST_CENTAUR_C9  ({C9:.9f}f)   /* h4: the lone center tap */')
print(f'#define FROST_CENTAUR_P9_C ({R9:.9f}f)   /* h1: the odd (x0+x3) pair */')
print(f'#define FROST_CENTAUR_P9_D ({T9:.9f}f)   /* h3: the odd (x1+x2) pair */')