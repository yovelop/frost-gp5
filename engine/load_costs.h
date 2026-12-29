/* DSP load of the experimental 48 kHz native NAM build, in cycles a block of 255,808. Included by engine/load_budget.h. */
#define FROST_LOAD_BASE_CYCLES 45400u
#define FROST_LOAD_BUDGET_DEFAULT 211000u   /* 48 kHz: 230,000 x 255,808 / 278,494 */
static const uint32_t frost_load_cost[FROST_EFFECTS] FROST_XDATA={
     /* Measured on the pedal on 2026-12-24 (image 3f384c8c, efficiency rounds 1 to 3), plus 2 %: each effect between
      * GAIN +24 dB and GAIN -24 dB fed with the input's hiss, its cost the block mean over the same chain without it, at
      * the dearest value of each switch tried on its own (types with a table below: at their default). Kept from before:
      * IR and NAM (3 and 33: alone in an otherwise empty chain), SPLIT (84: nothing fed its second path here), 38 and 57
      * (never reach the DSP: old presets load them as HLPF and GAIN).
      * The same chain settles at one of two totals about 6,200 apart, depending on what was loaded before; the budget
      * leaves room for that. Re-measured 2026-12-29 (image 02d5cbaf, default knobs, the STOCK phases of the AA run,
      * tools/measure_aa_modes.py): DRIVE, BLUESY, OBSESS, ORANGE, RANGER, CHIME, SAW and BASSAMP measure above the
      * table -- raised to measured + 2 %; the rest measure within it (FRACTURE 48 %, BASSDRV 73 % of the table). */
     2900, 6300, 4900, 9100, 12000, 21900, 17200, 20200,
     37700, 26100, 32400, 35700, /* 11 HORSE: every OS mode measured on the pedal 2026-12-28 (image f43c74a2): HORSE alone
      * at GAIN 70, TREBLE/OUTPUT 50, INSTR 0, against the empty-chain baseline (14,223 cycles/block), 30 s phases over
      * ~95 windows each, the cost the block mean over the same chain without it; repeatability across runs within 0.2 %.
      * The OS parameter sets the cost (frost_load_mode_param), so admission costs it per mode (frost_load_horse_os
      * below: measured + 2 %, rounded up), like SPACE MODE / WHAMMY INTERVAL / HARMNY VOICE; the table default is the
      * default mode (STOCK, measured 34,992 + 2 % = 35,700) for mode-unknown reads. Measured (cycles/block):
      * STOCK 34,992, x2f 34,756, pw4 38,740, AA2 58,546, AA4 102,981, A22 43,444, A3f 40,829, 2XF16 80,952,
      * 2XF96 157,373, 1.5XF32 108,826, 1.5XF64 139,803 -- the old cost model understated AA2/AA4 (1.2-1.7x) and the
      * OSFIR modes (1.7-3.0x), overstated x2f/pw4/A22/A3f (6-41 %). Modes: STOCK = the original 48k path;
      * x2f/pw4 = KLONOS's folded FIR modes (centaur_fir8_pair, folded into HORSE 2026-12-28); AA2/AA4/A22/A3f = the AA
      * interpolators; 2X_16/2X_96 = 2x halfband polyphase FIR (odd N, pre-add-folded symmetric arm); 15X_32/15X_64 =
      * the 1.5x odd-N redesign (N=33/63, hr_dot_z3 zero-tap skip); ADAA1 clippers. The halfband modes (HB/HB4X/HB+AA),
      * AA3 and A2t were removed 2026-12-28 to fit the module in the effect memory pool. */ 28200, 43100, 44400, 31800,
     34100, 15600, 17000, 26300, 33700, 11900, 25800, 19300,
     17100, 18300, 24800, 6800, 72700, 9500, 18500, 25300,
     7400, 13500, 39700, 26300, 21300, 12700, 7200, 20500,
     8500, 23100, 23500, 32300, 26600, 30900, 32200, 32400,
     30900, 66500, 66600, 66600, 19200, 7500, 7200, 11600,
     33600, 5100, 6500, 14000, 19600, 53600, 26100, 39300,
     38100, 37600, 14800, 9700, 33700, 23100, 45000, 18000,
     20800, 48300, 25500, 33800, 20100, 12100, 5000, 3200,
     14300, 19800, 6000, 12100, 46200, 23900, 13200, 6700,
     23300, 6700, 20400, 9600, 16900, 14500, 38100, 14400,
     24700, 21700, 10300, 22600, 53300, 28000, 9700, 12600,
     7400, 15900, 39800, 17200, 16200, 13100, 12100, 43900,
     58400, 29500, 33000, 71400, 21100,
     /* 117 TS808 OPNR: NOT measured. OpenRig's TS808 port -- the same op budget as CLEARDRV (HP, gain,
      * Pade clipper, blend, LP, level; measured 14,300 on 2026-12-24): 14,300 + 2 % = 14,586, rounded up.
      * Its AA modes (2026-12-29: STOCK / ADAA / 2x / 2x+ADAA) are priced per mode in frost_load_aa_delta
      * (load_budget.h), likewise estimated, not measured.
      * Measure with tools/block_arm_bench.py (TS808 OPNR) and on the pedal. */
     14600
};
/* NAM with its tone or cuts in use (type 33 in the table: all flat). Pedal 2026-12-23, NAM alone over the empty chain, median:
 * 11,012 flat, 15,394 tone, 15,622 both cuts, 20,015 everything. An earlier image measured 13,272 flat, so the table keeps
 * that reserve: 13,500 and 22,300. */
#define FROST_LOAD_NAM_SHAPED 22300u
typedef char FrostLoadCostTable[(sizeof frost_load_cost/sizeof frost_load_cost[0]==FROST_EFFECTS)?1:-1];
static const uint32_t frost_load_rv6_mode[4] FROST_XDATA={24500,26300,28200,38800};
static const uint32_t frost_load_shimmer_quality[2] FROST_XDATA={33700,33900};
static const uint32_t frost_load_reverb_quality[2] FROST_XDATA={37700,55900};
static const uint32_t frost_load_reverse_quality[2] FROST_XDATA={18000,31600};
static const uint32_t frost_load_tape_quality[2] FROST_XDATA={23500,16700};
static const uint32_t frost_load_dualecho_quality[2] FROST_XDATA={23000,29500};
static const uint32_t frost_load_verbity2_quality[2] FROST_XDATA={48300,22900};
static const uint32_t frost_load_lofi_quality[2] FROST_XDATA={20800,22300};
static const uint32_t frost_load_clearcoat_quality[2] FROST_XDATA={33800,50300};
static const uint16_t frost_load_whammy_interval[7] FROST_GAP_DATA_OR(FROST_XDATA)={531,538,480,499,584,787,590};
static const uint16_t frost_load_harmny_voice[6] FROST_GAP_DATA_OR(FROST_XDATA)={714,740,784,832,748,782};
/* HORSE by OS (measured 2026-12-28, image f43c74a2, HORSE alone against the empty-chain baseline at GAIN 70,
 * 30 s phases over ~95 windows each, the block mean over the chain without it; each measured + 2 %, rounded up):
 * STOCK 35,700, x2f 35,500, pw4 39,600, AA2 59,800, AA4 105,100, A22 44,400, A3f 41,700, 2XF16 82,600,
 * 2XF96 160,600, 1.5XF32 111,100, 1.5XF64 142,600. The dearest (2XF96) overloads a nine-slot chain
 * (294,900 of 211,000); STOCK fits one (170,000). The old cost model (effects/common/horse_os_fir.h)
 * understated the OSFIR modes ~10x per tap -- it priced each FIR MAC at an ideal 2 cyc, but the real
 * per-tap cost is ~30 cyc (the marginal 2X_16->2X_96 step measured 76,421 cyc/block vs the model's
 * 7,700): the bottleneck is the per-tap overhead (the ring-mask indexing + the loop), not the MAC
 * count, so the MAC-reducing optimizations (the pre-add fold, the zero-skip) went to waste. Moving
 * the 2x arm tables to .data (RAM) measured slightly worse (+2.8 % for 2XF96, +0.8 % for 2XF16):
 * the flash reads were already cheap (the flash cache), and the RAM tables contend with the
 * ring-buffer reads in the L1, growing with the tap count. The lever is the per-tap access, taken
 * mode-specifically and measured (horse_os_fir.h): the split pointer walks (mask-free, bit-exact)
 * win on hr_dot (-5.1 / -7.5 % for 1.5XF32 / 1.5XF64) and the deep 2x arm (-2.4 % for 2XF96); the
 * shallow arm (2XF16, hp = 4) keeps the indexed form -- the split setup (the wrap computation, the
 * two loop preambles, the pointer spills) outweighs its 4-iteration loop (+10 %). Not the
 * coefficient placement.
 * 2026-12-28: the mode replacements -- OS 4/5 = allpass_4x (the published s2 lattice cascade
 * 48->192->48, plain clippers), OS 8 = allpass_2x_AA (the published s1 allpass 48->96->48, ADAA1
 * clippers, state z[12..23]), x2f/pw4 = the 9-tap pre-add-folded pair (the same op budget as the
 * 8-tap, odd-N lone-center, better 36..46 kHz rejection). The allpass modes have no history
 * rings -> no per-tap overhead (the measured FIR bottleneck).
 * 2026-12-28 (0.5.4, image 2f5de27b, measured on the pedal -- baseline 14,175, ~95 windows
 * each): allpass_4x (OS 4/5) 61,888 / 61,871 -- the two switch positions of the same path agree
 * within 0.03 %; vs the old AA4 105,100 that is -41 %, vs the old A22 44,400 +39 % (the sound
 * choice, not the cost: A22's cheap 2x linear path became the dearer 4x allpass). allpass_2x_AA
 * (OS 8) 68,385 -- vs the 2XF96's 160,600 that is -57 % (the per-tap bottleneck gone; above the
 * ~47k estimate -- the FPU unit price is conservative). The 9-tap x2f/pw4: 35,367 / 39,232 --
 * within the 8-tap's margins (35,500 / 39,600), as designed (the same op budget). The unchanged
 * modes measure 0-7 % below the f43c74a2 table (the measurement spread). The table is now
 * measured on 0.5.4 throughout; the dearest (1.5XF64, 125,100) still overloads a nine-slot
 * chain, STOCK fits one.
 * 2026-12-29 (0.5.6, image 02d5cbaf) re-measured the same way: ten of the eleven modes reproduce the
 * table; OS 9 measures 99,442 (+1.3 % over the 0.5.4 value, inside the measurement spread) -- its
 * admitted value raised to 1,015 (measured + 2 %), still covering. */
static const uint16_t frost_load_horse_os[11] FROST_GAP_DATA_OR(FROST_XDATA)={356,361,401,607,632,632,415,802,698,1015,1251};
/* AA (2026-12-29): the measured AA-mode deltas, in hundreds of cycles, by type -- frost_load_aa_delta
 * adds them to frost_load_cost (0 = no AA mode). Pedal 2026-12-29 (flashed 0.5.6, image 02d5cbaf): each
 * effect alone at its default knobs against the empty-chain baseline (14,175 cycles/block), 10 s phases
 * over ~36 windows each (median gate 6), the cost the block mean over the same chain without it
 * (tools/measure_aa_modes.py); the delta = the AA mode's cost over STOCK's. The delta is gain-independent
 * (DRIVE at GAIN max and RANGER at BOOST max measure within 0.1 % of their defaults), so the default-knob
 * deltas hold at any knob. Each measured + 2 %, rounded up to 100. 4x_AA runs on DRIVE, RANGER and CRUSH
 * only (frost_load_modes); their frost_load_aa_4x entries are 0 elsewhere. Measured deltas (cycles over
 * STOCK): DRIVE 2x 23,587 / 4x 50,875, SCREAM 24,546, BLUESY 32,237, BREAK 22,890, OBSESS 42,944,
 * YELLOW 25,219, CLEARDRV 22,046, RANGER 2x 27,618 / 4x 51,704, TAPESAT 20,396, BASSDRV 34,597,
 * ORANGE 46,661, MOUSE 29,658, PLUS 31,878, MEGA 34,429, SAW 33,165, FACE 36,398, BIG PI 33,164,
 * BLAST 34,079, CRUSH 2x 10,162 / 4x 21,616, CLIPPER 22,606, OCTAVIA 49,828, FRACTURE 21,356,
 * US-DLX 47,872, US-DBL 47,851, CHIME 47,822, JAZZ 47,871, SL-100 81,165. The clean amp heads and the
 * SL-100 run their whole clip section up the lattice at 96 kHz (SL-100 the dearest); the flat estimates
 * of 2026-12-29 (334 / 275 hundreds, from HORSE's allpass deltas) understated them and the 4x modes and
 * overstated CRUSH. The tables read from dsp-data flash where the control path reads them (like the
 * frost_params tables); the gap beside the quick-recall code has only 16 bytes left. */
static const uint16_t frost_load_aa_2x[FROST_EFFECTS] FROST_XRODATA={
      0, 0, 0, 0, 241, 0, 0, 0,
      0, 251, 329, 0, 234, 439, 476, 303,
     326, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
     282, 0, 0, 372, 0, 489, 489, 488,
     489, 0, 0, 0, 0, 0, 104, 0,
     339, 0, 0, 0, 0, 828, 258, 352,
     339, 348, 0, 0, 0, 209, 0, 0,
      0, 0, 0, 0, 231, 0, 0, 0,
      0, 509, 0, 0, 0, 0, 0, 0,
     225, 0, 0, 0, 0, 0, 218, 0,
      0, 0, 0, 0, 353, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0
};
static const uint16_t frost_load_aa_4x[FROST_EFFECTS] FROST_XRODATA={
      0, 0, 0, 0, 519, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
     528, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 221, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0, 0, 0,
      0, 0, 0, 0, 0, 0
};
typedef char FrostLoadAa2xTable[(sizeof frost_load_aa_2x/sizeof frost_load_aa_2x[0]==FROST_EFFECTS)?1:-1];
typedef char FrostLoadAa4xTable[(sizeof frost_load_aa_4x/sizeof frost_load_aa_4x[0]==FROST_EFFECTS)?1:-1];
