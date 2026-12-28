# Что полезного из openrig-tonex-one (askitcommv-bit/openrig-tonex-one)

Прошивка Tonex One / TONEX Pedal: bare-metal NAM A2-Lite на Cortex-M7 (i.MX RT1061, 600 MHz),
48 kHz, USB Audio + MIDI. Другая архитектура (ITCM/OCRAM/SDRAM, UAC2), но много приёмов переносимы
в frost-gp5 (Cortex-M4, overlay-пул, 48 kHz, 64-sample блоки).

Источник: README + CHANGELOG.md + fw/*.h (hdr_adc.h, ik129_dualgain.h, codec_hiir.h, comp.h,
dsp_math.h, dsp_block.h, pot_scan.h, sw_fade.h, codec_ring_guard.h, usb_mono.h, spectrum.h,
cold-code-design.md, ik129.md).

## 1. Чистый и бесшумный входной сигнал

### 1.1 Dual-ADC HDR stitcher (`hdr_adc.h`) — ГЛАВНАЯ находка
- Tonex One оцифрывает гитарный вход **двумя параллельными analog-путями** AK4619VN:
  - **ADC1L** (high-gain, low-noise): +21.5 dB hotter, ~123 dB dynamic range (тихие passage,
    sustain tails), но hard-clipping выше ~0.95 FS на hot humbuckers.
  - **ADC1R** (low-gain, high-headroom): полные ~+12 dBu instrument headroom (стандарт DAW/HX
    Stomp/NAM calibration), noise floor на ~18 dB выше.
- **Stitcher** сшивает оба на шкалу ADC1R (0 dB reference):
  - Ниже 0.65 FS → 100% нормализованный ADC1L (ультранизкий шум).
  - Выше 0.90 FS → 100% ADC1R (полный headroom, zero clipping).
  - Между → **C1 smoothstep crossfade**, управляемый zero-attack / ~42 ms-release peak-огибающей
    от max(|L|, G·|R|), capped (1.65) — loud transients переключаются на sample 0, без
    zero-crossing chatter; 10 ms DC blocker settle перед blend обратно.
- Замеры на живом железе: G = 11.947 (+21.545 dB, flat ±0.01 dB 20 Hz..20 kHz), polarity +1,
  ADC1R delay'ится на 1 sample для alignment (SAI1 TDM128 delivers ADC1L на 1 sample behind
  ADC1R → phase match +14 dB tighter на HF transients).
- До v1.3.56 dsp.c усреднял 0.5·(L+R) → +16.2 dB unintended gain + clipped peaks прямо в rig.
- **Применимость к frost-gp5:** если у GP5-кодека есть dual-gain пути (или аналоговый dual-path) —
  прямой перенос stitcher'а. Если single ADC — идея переносится на **gain staging**: envelope-
  crossfade между "чистым тихим" и "headroom" путями тракта. Также: **1-sample alignment** двух
  путей/leg'ов (у Tonex #53: две balanced legs right-канала на 1 sample apart → treble rolloff;
  фикс: SAI1 slot 0 delay 1 sample).

### 1.2 Asymmetric dual-ADC HDR + Short-Delay ADC (CHANGELOG v1.3.58/v1.3.65)
- v1.3.58: raise ADC1 analog PGA +6 dB, ADC2 при 0 dB → ~+6 dB cleaner low-level noise floor +
  exact +12.0 dBu headroom при 0 dB Input Trim (zero hard-clipping на hot humbuckers).
- v1.3.65: ADC1 PGA +6→0 dB, HDR ratio re-measured 11.947, HDR_ADC_REF_DB = 0.0 (~+12.3 dBu
  при 0 dBFS).
- **Short-Delay ADC digital filter** (Reg 0x0A = 0x22, Short-Delay Sharp Roll-off):
  **-14 samples / -0.29 ms latency, zero pre-ringing** — codec-фильтр с минимальной задержкой.
- **Применимость:** настройка codec-фильтра GP5 (если есть цифровой фильтр с pre-ringing —
  заменить на short-delay/linear-phase); analog gain staging (PGA steps).

### 1.3 DC blocker + warm-up seeding
- `codec_read_48`: "normalized float -1..+1, **DC-blocked**" — DC blocker на входе.
- CHANGELOG v1.3.50: NAM warm-up **seed'ит DC filter**capture'а → comes in without a step
  (фикс Y-split pop, #58). Preset change: оба NAM unit'а берут warm-up path, что seed'ит DC blocker.
- **Применимость:** GP5 input path — DC blocker + seed его state при preset/эффект-switch
  (иначе pop на первом сэмпле нового тракта).

### 1.4 Input Pad (hot pickups)
- Input Pad (off by default): turns input down **before the converter** — 6 dB (ToneX One),
  12 dB (TONEX Pedal) для very hot pickups.
- **Применимость:** аналоговый pad до ADC для hot pickups (GP5: если input clips на humbuckers).

### 1.5 Hiss guard (compressor, `comp.h`)
- "A hiss guard **withdraws the added gain between notes, never below unity** (it is not a gate)"
  — компрессор убирает makeup-gain между нотами (тишина → unity, без hiss boost).
- Опциональный per-block flag (CHANGELOG #72): disable -60 dB low-level boost pullback для
  full natural sustain.
- OTA-модели (Dyna/Ross/Blend): detector follows the circuit's **own output** (feedback loop) →
  pick clicks through before it clamps, note swells back.
- **Применимость:** GP5 drive/comp-модули — gain-withdrawal между нотами (drive с makeup gain
  шумит на тихой игре; analog: "больше gain на тихом сигнале" → withdraw при низком envelope).

## 2. Калибровка громкости входа

### 2.1 NAM Input Cal (калибровка от capture-данных)
- CHANGELOG v1.4.x: "NAM calibration from the capture's own data" — каждый NAM block имеет
  **Input Cal switch**, который **matches the capture's recorded input level** к референсу
  ToneX One (+12.3 dBu). Capture записан на другом уровне → калибровка выравнивает.
- `unsaved_cal.h`: level belongs to the capture — unsaved capture в slot несёт свой level
  (иначе switch preset↔playback = 12 dB too loud hot capture over quiet one).
- **Применимость:** GP5 preset'ы/эффекты с input-level calibration — уровень входа привязан к
  источнику (capture/preset), а не к slot.

### 2.2 Runtime gain measurement (`ik129_dualgain.h`)
- Gain между dual-путями **measure'ится из playing**: least squares (hi = gain·lo) over 0.5 s
  usable samples (high-gain channel выше шума, не within 50 ms of clipping); correlation gate
  (r² > 0.99), gain range gate (+14..+26 dB); **until measured → low-gain channel alone**.
- Holdoff после clipping (50 ms), PGA transition holdoff → smooth fade back, zero crossover glitch.
- **Применимость:** runtime-калибровка任何 gain-пути GP5 (если dual-path): measure из игры,
  не hardcode; fallback до измерения.

### 2.3 Input reference / trim
- `HDR_ADC_REF_DB` / `Board::level_ref()`: reference level per board (+12.3 dBu 0 dBFS);
  Input Trim (0 dB net) + pad; `codec_set_adc_gain_step` (-6..+9 dB analog preamp steps),
  `codec_set_input_pad`.
- **Применимость:** GP5 — явный input reference (dBu при 0 dBFS) + trim/pad steps;
  calibration привязана к board/референсу.

## 3. Уменьшение задержки input→output

### 3.1 Малые DSP-блоки (`dsp_block.h`) — ГЛАВНАЯ находка для latency
- CHANGELOG (v1.6.0): "**Much lower latency.** Converters now run at **192 kHz** and the effects
  in blocks of **12 samples**, on both pedals. A ToneX One measured **1.0 ms** from input to
  output with one NAM capture playing; it was **3.9 ms**."
- `dsp_block.h`: DSP_BLOCK_SIZE configurable (8/12/16/24/48, divides 48, multiple of 4).
  12-sample блок = 0.25 ms (vs 48 = 1 ms) → 4× меньше block-latency.
- **Применимость:** GP5 обрабатывает 64-sample блоки (1.33 ms). Малый блок → меньше latency,
  но больше per-block overhead (loop/clipper setup). Tonex жертвует efficiency ради latency;
  GP5 — компромисс (12-24 sample блоки для latency-критичных трактов, 48-64 для тяжёлых).
  Trade-off: fixed-cost blocks (clipper state, ring setup) амортизируются хуже на малых блоках.

### 3.2 192 kHz converters (oversampled codec)
- Converters at 192 kHz → codec digital filters короче (меньше group delay), ADC/DAC filter
  latency падает. Short-Delay ADC filter: -0.29 ms (vs обычный ~-1..-2 ms).
- **Применимость:** GP5 codec — если支持 96/192 kHz, oversampling сокращает filter delay;
  HIIR allpass resampler (ниже) — дешёвая sample-rate conversion без block delay.

### 3.3 Knob/ADC scan spread (`pot_scan.h`)
- Knobs read **one after the other in the background** (~45 us each): waiting for all four in
  one go kept audio waiting 0.18 ms every 10 ms (> half of what the DAC holds next to a heavy
  preset). Timeout 1 ms (converter that doesn't answer never stops controls).
- **Применимость:** GP5 — если knob/ADC reads блокируют audio tick, spread'ить по ticks
  (один pot per tick, timeout guard).

### 3.4 Ring guard (`codec_ring_guard.h`)
- RX/TX ring trim logic: `codec_rx_should_trim` (rx_avail > tx_target → trim), reprime/underrun
  excess — audio pipeline stability без накопления latancy drift.
- **Применимость:** GP5 audio pipeline — ring/queue guard против latency drift + underrun.

## 4. DSP-оптимизации (переносимые)

### 4.1 HIIR allpass halfband resampler (`codec_hiir.h`) — ПЕРСПЕКТИВНО для OSFIR!
- Shared **2x/4x polyphase allpass HIIR half-band resampler** (ToneX One + TONEX Pedal):
  first-order allpass stages (`ap1_step`: y = z + c·x; z = x - c·y) — **2 mul + 2 add per stage,
  NO history buffer, NO ring mask**. 3 stages/branch (order 6) или 2 (order 5).
- Это **альтернатива FIR halfband** для oversampling: allpass-lattice halfband вместо
  Kaiser-FIR MAC'ов. У frost-gp5 OSFIR 2x-режимы = 48-tap FIR (2XF96 ~153k cyc) — allpass
  halfband (~6 stages × 4 ops = ~24 ops/output) **на порядок дешевле**, чем 48 MAC + per-tap
  overhead. Ценой: другой phase/magnitude response (allpass ≠ Kaiser FIR) — звук изменится.
- **Применимость:** ОСНОВНОЙ кандидат замены OSFIR 2x/1.5x halfband'ов — дешёвый oversampling
  без ring-mask bottleneck (наш замер: bottleneck = per-tap overhead, не MAC'ы; allpass
  вообще убирает history/ring). Sound-差异 → audition nötig.

### 4.2 libm-free polynomial math (`dsp_math.h`)
- **fast_tanh**: Pade-approx (exact at 0, saturating ±1 beyond ±2.5), в `.itcm`.
- **fast_exp2**: ~0.003 cent error (полином + exponent bits).
- **fast_log2**: ~1e-4 error (exponent bits + 5th-order mantissa poly); **log2(e) scaling fix**
  (без него result jump'нул 0.31 = 1.85 dB на каждой power of two → compressor "fireworks"
  crackle, найден в v1.3.8 tests).
- `db_to_lin_approx` / `lin_to_db_approx`, `coef_ms` (one-pole smoothing), `dsp_gain_step`
  (preset volume ramp ~2.6 ms, ending exactly on target).
- **Применимость:** GP5 clipper/comp math — polynomial tanh/exp2/log2 вместо libm (GP5 уже
  имеет clip curves; tanh-approx может заменить soft-clip вычисление). log2(e)-fix — грабли,
  которые стоит проверить в GP5 ( discontinuity на power-of-two уровнях).

### 4.3 Click-free switching (`sw_fade.h`, CHANGELOG v1.3.50)
- Preset-switch fade: **smoothstep**, фаза t **moves from where it is** (switch landing during
  a fade carries on from the heard level; restart jumps to full = click).
- v1.3.50: NAM capture **warms up out of earshot** (seed'ит DC filter), comes in once ready;
  modulation/pitch delay lines **cleared in the background** during switch; guitar signal
  fades down+back up with output during switch (new preset's amp not hit by full-level note).
- **Применимость:** GP5 preset/эффект-switch — phase-continuous fade + warm-up seeding
  (anti-pop/thump), background clearing delay-lines.

### 4.4 Knob glide / pickup (CHANGELOG v1.6.x)
- "Knobs and expression pedals **glide without zipper noise**" (v1.6.2); knob **pickup** (off by
  default): knob does nothing until it passes the set value (no jump after preset change).
- **Применимость:** GP5 knob'ы — glide (zipper noise) + pickup.

### 4.5 Stereo downmix detection (`usb_mono.h`)
- USB re-amp stereo→mono: right counts from 1% of left (-40 dB), hysteresis, 5 ms mix glide,
  pause → next sound judged by itself. Per-sample L/R switch crackled (up to v1.4.14).
- **Применимость:** GP5 mono input — низкая релевантность, но паттерн "detect-for-sound, glide
  the mix" переносим на любой stereo-source.

### 4.6 Global output limiter (CHANGELOG v1.3.60, #46)
- Transparent stereo-linked peak limiter после Master Volume, trails sum across all presets,
  ~0.08% CPU, fast transparent attack, 2 ms peak hold, smooth release.
- **Применимость:** GP5 output limiter (защита от clipping на hot preset'ах, дешёвый).

## 5. Архитектура памяти (валидация overlay-пула)

### 5.1 Cold code in slow RAM (`cold-code-design.md`)
- **Cold code (SysEx, QSPI backup, NAM load, preset save) executes from SDRAM**; hot code
  (audio ISR, DSP block, NAM engine) stays in OCRAM/ITCM. `.text.boot` ~65 KB → OCRAM boot
  image ~115 KB (22 KB free). COLD_TEXT/COLD_RODATA sections, OCRAM LMA + SDRAM VMA, blob
  extracted by loader.
- **Применимость:** GP5 overlay-пул (`.ovl.<id>` → LARGE RAM pool) — та же идея (cold в медленной
  RAM, hot в быстрой). Валидация паттерна; Tonex добавляет "blob extraction + MPU" детали.

### 5.2 Spectrum sliced analysis (`spectrum.h`)
- Live spectrum (2048 FFT, 64 log bands 20 Hz..20 kHz) для EQ graph: audio thread копирует block
  in/out в rings; main loop берёт **один slice < 0.1 ms** за шаг (25×/s) — never blocks audio.
- Capture from ITCM, analysis from L1-cached SDRAM (COLD_TEXT), FFT workspace в DTCM.
- **Применимость:** GP5 tuner/meter/analysis — sliced step (< 0.1 ms/шаг), rings от audio thread.

## Сводка приоритетов (по интересам пользователя)

| # | Приём | Tonex-файл | Применимость к frost-gp5 |
|---|---|---|---|
| 1 | Dual-ADC HDR stitcher (clean/quiet input) | hdr_adc.h, ik129_dualgain.h | Прямой (если dual-path ADC) / gain-staging идея |
| 2 | Runtime gain calibration (least squares) | ik129_dualgain.h | Прямой (dual-path) / паттерн calibration |
| 3 | Input reference + trim/pad | codec.h, HDR_ADC_REF_DB | Прямой (input calibration GP5) |
| 4 | Short-Delay ADC filter (-0.29 ms) | hdr_adc.h (Reg 0x0A) | Концепт (codec filter latency GP5) |
| 5 | DC blocker + warm-up seeding | codec.h, CHANGELOG v1.3.50 | Прямой (anti-pop GP5 switch) |
| 6 | Малые DSP-блоки (12 sample = 0.25 ms) | dsp_block.h, CHANGELOG | Компромисс (latency vs overhead GP5) |
| 7 | 192 kHz converters | CHANGELOG v1.6.0 | Концепт (codec oversampling) |
| 8 | **HIIR allpass halfband** | codec_hiir.h | **Высокая — замена OSFIR halfband (дешевле ring-FIR)** |
| 9 | libm-free poly math (tanh/exp2/log2) | dsp_math.h | Прямой (clipper/comp math GP5) |
| 10 | Hiss guard (gain withdrawal) | comp.h | Прямой (drive/comp GP5) |
| 11 | Knob scan spread | pot_scan.h | Прямой (если GP5 ADC блокирует audio) |
| 12 | Ring guard | codec_ring_guard.h | Прямой (audio pipeline stability) |
| 13 | Click-free switch (sw_fade + warm-up) | sw_fade.h, CHANGELOG | Прямой (GP5 preset switch) |
| 14 | Knob glide/pickup | CHANGELOG v1.6.2 | Прямой (GP5 knobs) |
| 15 | Output limiter (~0.08% CPU) | CHANGELOG v1.3.60 | Прямой (GP5 output protection) |
| 16 | Cold code (overlay валидация) | cold-code-design.md | Валидация паттерна GP5 |
| 17 | Spectrum sliced analysis | spectrum.h | Концепт (GP5 meter/tuner) |

**Top-3 для GP5:** (1) HIIR allpass halfband → дешёвый OSFIR (убирает ring-mask bottleneck);
(2) Dual-ADC HDR stitcher + runtime calibration → чистый тихий вход; (3) Малые DSP-блоки /
codec filter latency → меньше input→output задержка.