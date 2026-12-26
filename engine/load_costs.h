/* DSP load of the experimental 48 kHz native NAM build, in cycles a block of 255,808. Included by engine/load_budget.h. */
#define FROST_LOAD_BASE_CYCLES 45400u
#define FROST_LOAD_BUDGET_DEFAULT 211000u   /* 48 kHz: 230,000 x 255,808 / 278,494 */
static const uint32_t frost_load_cost[FROST_EFFECTS] FROST_XDATA={
     /* Measured on the pedal in this build on 2026-12-23, plus 2 %: each effect fed amplified input hiss, its cost the
      * block total over the same chain without it, at the dearest value of its switches. IR and NAM (types 3 and 33):
      * alone in an otherwise empty chain; types 1, 2, 5, 6, 9, 19, 29 and 39 keep that figure where it was higher.
      * 39 (ENVWAH) stands at its default MODE; the dearest adds 3,300, which the budget leaves room for. 38 and 57
      * never reach the DSP (old presets load them as HLPF and GAIN).
      * The same chain settles at one of two totals about 6,200 apart, depending on what was loaded before; the budget
      * leaves room for that. */
     3400, 7300, 5000, 9100, 9800, 21400, 18500, 20100,
     58800, 25400, 30800, 68000, /* 11 HORSE: dearest OS mode (HB4X) estimated, NOT measured; STOCK 34600 measured 2026-12-23. OS estimates (cycles/block): STOCK 34600, 2X 40000, 3X 46000, HB 42000, HB4X 68000 (4x cascaded halfband), HB+AA 52000, AA2 48000, AA3 54000, AA4 60000, A2t 40000, A22 56000, A3f 58000. Measure each alone on the pedal. */ 28000, 39700, 38600, 28800,
     34200, 18400, 20000, 43200, 39500, 18000, 27900, 17400,
     16000, 17600, 24600, 6300, 97300, 13800, 23500, 31600,
     14400, 13500, 44200, 27300, 21900, 9700, 7200, 16300,
     14400, 29300, 25600, 31900, 26700, 34100, 31900, 34200,
     36000, 68800, 72300, 72300, 23600, 10200, 13800, 12500,
     35100, 5100, 6000, 21500, 27400, 68400, 25800, 37200,
     36000, 40100, 26100, 10900, 33600, 24100, 47500, 16400,
     22000, 47200, 22700, 36100, 20200, 12000, 6200, 6500,
     28500, 19100, 6200, 12200, 46200, 23000, 12000, 6000,
     22800, 12000, 19700, 9100, 16900, 13400, 35600, 12200,
     23900, 21300, 14000, 26700, 60000, 15500, 9500, 9900,
     7200, 16200, 39700, 17500, 17100, 19800, 13800, 43700,
     89500, 28500, 33900, 95800, 24100,
     88000   /* KLONOS (117): NOT measured; estimated, the dearest OS mode (HB4X). The dirt path runs
       * above the sample rate; the OS modes estimate (cycles/block): 2X 50000, 3X 58000, HB 54000 (a
       * halfband IIR pair at 2x, proper image rejection), HB4X 88000 (the halfband pair cascaded at 4x:
       * up 48->96->192, clip, down 192->96->48), HB+AA 66000 (HB + ADAA1 on the clippers), AA2 62000,
       * AA3 68000, AA4 74000 (N-times interpolation + ADAA1), A2t 52000 (ADAA2 true at the sample
       * rate), A22 70000 (2x + ADAA2 true), A3f 72000 (3x + fast ADAA3), x2f 53000 (2x + polyphase 8-tap FIR + plain clippers; the FIR replaces the cheap linear interpolation: 2 substeps x 8 taps x 64 samples ~ 2-4k cycles of MACs and delay moves, ~+3000 over 2X), pw4 55000 (2x polyphase + fast ADAA4; the four-sample moving average on both clippers ~+2000 over x2f). x2f / pw4 are cheaper than HB4X, so the dearest stays HB4X and the catalog load is unchanged. ADAA1 at Nx clips the segment
       * mean per substep; ADAA2 true is a cubic-knee mean, dearer still. Measure each mode alone on the
       * the slot-load meter while playing; the budget leaves room at the dearest. */
};
/* NAM with its tone or cuts in use (type 33 in the table: all flat). Pedal 2026-12-23, NAM alone over the empty chain, median:
 * 11,012 flat, 15,394 tone, 15,622 both cuts, 20,015 everything. An earlier image measured 13,272 flat, so the table keeps
 * that reserve: 13,500 and 22,300. */
#define FROST_LOAD_NAM_SHAPED 22300u
typedef char FrostLoadCostTable[(sizeof frost_load_cost/sizeof frost_load_cost[0]==FROST_EFFECTS)?1:-1];
static const uint32_t frost_load_rv6_mode[4] FROST_XDATA={43200,42800,48300,57900};
static const uint32_t frost_load_shimmer_quality[2] FROST_XDATA={33600,33800};
static const uint32_t frost_load_reverb_quality[2] FROST_XDATA={58800,98200};
static const uint32_t frost_load_reverse_quality[2] FROST_XDATA={16400,28300};
static const uint32_t frost_load_tape_quality[2] FROST_XDATA={25600,18200};
static const uint32_t frost_load_dualecho_quality[2] FROST_XDATA={21300,28500};
static const uint32_t frost_load_verbity2_quality[2] FROST_XDATA={47200,22000};
static const uint32_t frost_load_lofi_quality[2] FROST_XDATA={22000,23800};
static const uint32_t frost_load_clearcoat_quality[2] FROST_XDATA={36100,57600};
static const uint16_t frost_load_whammy_interval[7] FROST_GAP_DATA_OR(FROST_XDATA)={583,582,664,694,912,1192,681};
static const uint16_t frost_load_harmny_voice[6] FROST_GAP_DATA_OR(FROST_XDATA)={958,1077,1173,1204,855,882};
