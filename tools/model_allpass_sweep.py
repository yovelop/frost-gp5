r"""8 s LINEAR sweep 20 Hz -> 24 kHz spectrograms for the allpass/FIR modes, matching the
previous convention (spectro_50.py / old_spec.py): amplitude 0.25, GAIN 60, STFT 4096/1024
Hann, linear Hz axes (time=X, freq=Y), shared dB scale, inferno cmap, 16x9 dpi 100.
Rendered through the model_allpass signal chains (exact clipper + resampler ports).
Output: C:\Temp\opencode\allpass_model\sweep_<mode>_gain60.png

Run: py -3.14 tools/model_allpass_sweep.py   (~8-12 min: the FIR ports are per-sample loops)
"""
import math, sys
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import model_allpass as m

OUT = Path(r'C:\Temp\opencode\allpass_model')
OUT.mkdir(parents=True, exist_ok=True)
FS = m.FS
GAIN = 60.0
DRIVE = 1.0 + 60.0 * (GAIN * 0.01) ** 2          # = 22.6, klon_coef at GAIN 60

# ---- 8 s LINEAR sweep 20 Hz -> 24 kHz, amp 0.25 (the previous convention) ----
N = FS * 8
T = 8.0
t = np.arange(N) / FS
f0, f1 = 20.0, 24000.0
phase = 2 * math.pi * (f0 * t + (f1 - f0) * t * t / (2 * T))
sweep = 0.25 * np.sin(phase)
d = m.pre_drive(sweep, DRIVE)
print('sweep built; rendering modes...')

modes = {
    'STOCK':           m.stock_path(d),
    'x2f_9tap':        m.x2f(d),
    'pw4_9tap':        m.pw4(d),
    'allpass_2x':      m.allpass_2x(d, aa=False),
    'allpass_2x_AA':   m.allpass_2x(d, aa=True),
    'allpass_4x':      m.allpass_4x(d),
    'allpass_1.5x':    m.allpass_15x(d, aa=False),
    'allpass_1.5x_AA': m.allpass_15x(d, aa=True),
    'fir_2X96_AA':     m.fir_2x96_aa(d),
    'fir_15X64_AA':    m.fir_15x64_aa(d),
}
print('modes rendered')

# ---- STFT 4096 / hop 1024, Hann (the previous convention) ----
NPER, HOP = 4096, 1024
win = np.hanning(NPER)
freqs = np.fft.rfftfreq(NPER, 1.0 / FS)
starts = list(range(0, N - NPER + 1, HOP))
times = np.array([(s + NPER / 2) / FS for s in starts])

def stft_db(x):
    mag = np.array([np.abs(np.fft.rfft(x[s:s + NPER] * win)) for s in starts])
    return 20 * np.log10(mag + 1e-12)

db = {k: stft_db(v) for k, v in modes.items()}

# ---- shared dB scale across all (the previous convention) ----
gmax = max(float(v.max()) for v in db.values())
vmax = math.ceil(gmax)
vmin = vmax - 64
print(f'shared scale: [{vmin}, {vmax}] dB (global max {gmax:.1f})')

# ---- plot ----
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
for name, dB in db.items():
    fig, ax = plt.subplots(figsize=(16, 9), dpi=100)
    pm = ax.pcolormesh(times, freqs, dB.T, shading='nearest', cmap='inferno',
                       vmin=vmin, vmax=vmax)
    ax.set_xlabel('seconds')
    ax.set_ylabel('Hz')
    ax.set_ylim(0, 24000)
    ax.set_title(f'{name} — 8 s LINEAR sweep 20 Hz -> 24 kHz, GAIN 60 '
                 f'(linear Hz, dB shared scale [{vmin}, {vmax}])')
    cb = fig.colorbar(pm, ax=ax)
    cb.set_label('dB')
    fig.tight_layout()
    fn = f'sweep_{name}_gain60.png'
    fig.savefig(OUT / fn)
    plt.close(fig)
    print('wrote', fn)

print('done:', len(db), 'sweep spectrograms in', OUT)