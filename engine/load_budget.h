#ifndef FROST_LOAD_BUDGET_H
#define FROST_LOAD_BUDGET_H
/* 32i DSP load admission. A route or preset is refused (FROST_SLOT_DSP_LIMIT,
 * "DSP LIMIT" on the pedal) when its estimated DSP cycles per 64-sample block
 * exceed FROST_LOAD_BUDGET_CYCLES. The block deadline is 278,494 cycles (100%
 * on the DSP meter); the budget keeps room for the work outside the effects
 * (~30-40k: audio I/O, IR link, line stage), knob-edit commands and route fades.
 *
 * Estimate = FROST_LOAD_BASE_CYCLES + sum of the per-type costs of every
 * non-empty slot (bypassed slots included: they can be switched on later).
 * Costs are the slot-load meter maxima measured on the pedal, each type alone
 * with default settings, rounded up to 100 cycles: the larger of the silent
 * sweep (2026-11-23, build 32h) and a sweep WHILE PLAYING (2026-11-24, build
 * 32v; reverbs and delays cost more with a signal). SPACE is costed per MODE
 * (frost_load_rv6_mode): a preset uses its stored mode, a route change the
 * slot's current mode, and a MODE edit is refused when the new mode would not
 * fit (frost_slots_apply). Checked against the pedal while playing:
 *   SCREAM UK-800 IR DIGI SPACE(mode 2)  274,100  measured 272-278k, late blocks (refused now)
 *   BOOST  UK-800 IR DIGI SPACE(mode 2)  248,000  (factory Singing Lead since beta.10)
 * UK-800/CALI/BROWN re-measured silent after the tightening (2026-11-24,
 * candidate amp1): 81,674 each; their cost does not depend on the signal.
 * Re-measure when an effect's cost changes
 * (each effect alone on the pedal with the slot-load meter, while playing). */
#include "engine/metadata.h"
#include "engine/hot_code.h"
/* Tables and estimator keep their original dsp-data flash placement. Overlay
 * firmware copies the tables to RAM at boot for route/preset admission; DSP
 * code flash has no room.
 * Include from exactly one translation unit (firmware/protocol/slots.c). */
#include "load_costs.h"
#ifndef FROST_LOAD_BUDGET_CYCLES
#define FROST_LOAD_BUDGET_CYCLES FROST_LOAD_BUDGET_DEFAULT
#endif
/* GRAIN by QUALITY 0 = ECO (24,000 Hz), 1 = HQ (48,000 Hz) shares DUALECHO's two numbers (STD 22,100, HQ 23,000):
 * the LARGE estimator code (frost_load_mode_cost) is at its pinned size, and a table of its own, or a RAM copy
 * of one (the RAM tail ends at the pinned frost_ovl_pool2), moved pinned addresses. NOT measured: the static
 * estimate is ECO about 15,000, HQ about 24,000 (DENSITY 3); ECO is overstated until the pedal measures it. */
/* The estimate adds in hundreds of cycles, each cost rounded up (2026-12-14), so a cost fits in 16 bits. */
#define FROST_LOAD_HUNDREDS(cycles) (((cycles)+99u)/100u)
/* WHAMMY by INTERVAL (OCT DN, 5TH DN, 4TH UP, 5TH UP, OCT UP, 2OCT UP, DIVE) and HARMNY by VOICE (3RD UP, 5TH UP,
 * 6TH UP, OCT UP, 3RD DN, OCT DN), in hundreds. Pedal 2026-12-22, each setting alone in slot 1 while playing: the larger
 * of the block total over the empty chain and the slot maximum, plus 2 %. Where the pedal pass did not play a
 * setting's worst case, the measured cost is scaled by the ARM emulator's block maximum:
 *  - 2OCT UP is 1.9 % dearer part way down the pedal than at the toe (122,600 -> 125,000);
 *  - HARMNY's shift depends on SCALE: in PENTA a 5TH UP reaches 8 semitones, costing a sixth (93,800 -> 103,800), and
 *    a 6TH UP 10 semitones, costing the octave (102,600 -> 116,700).
 * WHAMMY at a fifth up and below shares 71,800: DETUNE (69,400) can be used with any INTERVAL.
 * Beside the lookup that reads them (RAM in the release profile), so there is no copy to fill at start-up. */
#define FROST_LOAD_MODE_UNKNOWN 255u
/* The two lookups below run on the command path only. In the GP-5 firmware they sit in the cold tail after .text
 * (.frost_quick_cold), out of line: in LARGE (.lcode) a twelfth QUALITY effect (GRAIN) made GCC 14.2 outline
 * frost_load_mode_param there and moved the pinned LARGE addresses; the cold tail keeps .text's boot order. */
#if defined(FROST_OVERLAYS) && defined(__arm__) && defined(GP5_FIRMWARE)
#define FROST_LOAD_LOOKUP FROST_GAP_OR(__attribute__((section(".frost_quick_cold"),noinline)))
#else
#define FROST_LOAD_LOOKUP FROST_LARGE_ONLY
#endif
/* The parameter whose value changes a block's cost: SPACE MODE (3), NAM
 * QUALITY (6), SHIMMER QUALITY (6), REVERB QUALITY (3), REVERSE QUALITY (4), TAPE QUALITY (7), VERBITY2 QUALITY (5), LOFI QUALITY (6), CLEARCOAT QUALITY (3), DUALECHO QUALITY (7), GRAIN QUALITY (7), WHAMMY INTERVAL (0), HARMNY VOICE (2), HORSE OS (4).
 * AA (2026-12-29): the AA switch on every overdrive / distortion pedal (appended
 * last on each effect's parameters) -- the same per-mode admission as HORSE OS. */
FROST_LOAD_LOOKUP static inline unsigned frost_load_mode_param(unsigned type)
{
    if(type==FROST_RV6||type==FROST_REVERB)return 3u;
    if(type==FROST_SHIMMER)return 6u;
    if(type==FROST_REVERSE)return 4u;
    if(type==FROST_VERBITY2)return 5u;
    if(type==FROST_LOFI)return 6u;
    if(type==FROST_CLEARCOAT)return 3u;
    if(type==FROST_TAPE || type==FROST_DUALECHO || type==FROST_GRAIN)return 7u;
    if(type==FROST_WHAMMY)return 0u;
    if(type==FROST_HARMNY)return 2u;
    if(type==FROST_KLON)return 4u;
    if(type==FROST_TS)return 5u;            /* SCREAM */
    if(type==FROST_BD2)return 4u;           /* BLUESY */
    if(type==FROST_BLUESBREAKER)return 5u;  /* BREAK */
    if(type==FROST_OCD)return 5u;           /* OBSESS */
    if(type==FROST_SD1)return 4u;           /* YELLOW */
    if(type==FROST_TIMMY)return 6u;         /* CLEARDRV */
    if(type==FROST_OVERDRIVE)return 3u;     /* DRIVE */
    if(type==FROST_TREBLE_BOOST)return 3u;  /* RANGER */
    if(type==FROST_TAPESAT)return 5u;       /* TAPESAT */
    if(type==FROST_BASSDRV)return 6u;       /* BASSDRV */
    if(type==FROST_DS1)return 3u;           /* ORANGE */
    if(type==FROST_RAT)return 5u;           /* MOUSE */
    if(type==FROST_DISTPLUS)return 3u;      /* PLUS */
    if(type==FROST_MT2)return 7u;           /* MEGA */
    if(type==FROST_HM2)return 5u;           /* SAW */
    if(type==FROST_VINTAGE_FUZZ)return 4u;  /* FACE */
    if(type==FROST_MUFF)return 4u;          /* BIG PI */
    if(type==FROST_FZ2)return 6u;           /* BLAST */
    if(type==FROST_CRUSHER)return 3u;       /* CRUSH */
    if(type==FROST_CLIPPER)return 5u;       /* CLIPPER */
    if(type==FROST_OCTAVIA)return 5u;       /* OCTAVIA */
    if(type==FROST_FRACTURE)return 6u;      /* FRACTURE */
    if(type==FROST_DELUXE||type==FROST_TWIN||type==FROST_AC30||type==FROST_JC120)return 7u;   /* the clean amp heads: AA at p[7] */
    if(type==FROST_SL100)return 8u;         /* SL-100: AA at p[8] */
    if(type==FROST_TS808_OPNR)return 4u;    /* TS808 OPNR: its own four-position AA switch at p[4] */
    return FROST_LOAD_MODE_UNKNOWN;
}
/* NAM's mode: 1 while BASS, MIDDLE, TREBLE, LOW CUT or HIGH CUT does something (effects/nam). p: its parameters. */
#define FROST_LOAD_NAM_FIRST 3u
FROST_LOAD_LOOKUP static inline unsigned frost_load_nam_mode(const float *p)
{return p[3]!=0.0f || p[4]!=0.0f || p[5]!=0.0f || p[7]>=20.0f || p[8]<19999.0f;}
/* How many values that parameter has. AA (2026-12-29): STOCK / 2x_AA on the
 * drives; STOCK / 2x_AA / 4x_AA on DRIVE, RANGER and CRUSH (their DSP share is
 * under 6.5 %, so they get the dearer 4x too). TS808 OPNR (2026-12-29): its own
 * four-position switch (STOCK / ADAA / 2x / 2x+ADAA -- its clip is OpenRig's
 * fast_tanh, not the repo's soft clip), priced per mode in frost_load_aa_delta. */
static inline unsigned frost_load_modes(unsigned type)
{ return type==FROST_RV6?4u:type==FROST_WHAMMY?7u:type==FROST_HARMNY?6u:type==FROST_KLON?11u:type==FROST_TS808_OPNR?4u:
  type==FROST_OVERDRIVE||type==FROST_TREBLE_BOOST||type==FROST_CRUSHER?3u:2u; }
/* The overlay firmware fills these once in fw_init. Keep the original flash
 * tables and estimator placement intact; only the command-path reads move. */
#if defined(FROST_OVERLAYS) && defined(__arm__) && defined(GP5_FIRMWARE)
static uint16_t frost_load_cost_ram[FROST_EFFECT_CAPACITY] FROST_RAM_TAIL;   /* this one and the ones below: FROST_LOAD_HUNDREDS */
static uint32_t frost_load_rv6_ram[4] FROST_RAM_TAIL;
/* Unused. Keeps the tables after it and frost_ovl_pool2 at their addresses (tools/prepare_gp5.py checks the pool). */
__attribute__((used)) static uint32_t frost_load_spare[2] FROST_RAM_TAIL;
static uint32_t frost_load_shimmer_ram[2] FROST_RAM_TAIL;
static uint32_t frost_load_reverb_ram[2] FROST_RAM_TAIL;
static uint32_t frost_load_reverse_ram[2] FROST_RAM_TAIL;
static uint32_t frost_load_tape_ram[2] FROST_RAM_TAIL;
static uint32_t frost_load_verbity2_ram[2] FROST_RAM_TAIL;
static uint32_t frost_load_lofi_ram[2] FROST_RAM_TAIL;
static uint32_t frost_load_clearcoat_ram[2] FROST_RAM_TAIL;
static uint32_t frost_load_dualecho_ram[2] FROST_RAM_TAIL;
#endif
/* The AA switch's estimated delta (load_costs.h), in hundreds; 0 = the table's default
 * (STOCK, or a mode-unknown read). Pedal-measured per type (2026-12-29, load_costs.h):
 * frost_load_aa_2x / frost_load_aa_4x hold 0 for the types without an AA mode.
 * TS808 OPNR (2026-12-29): its own four-position switch (frost_load_modes 4), priced here --
 * NOT measured, estimates from the measured 2x_AA lattice deltas (SCREAM 24,546, DRIVE 23,587):
 * ADAA (ADAA1 at 48 kHz, one clip) about 2,000; 2x (the plain s1 lattice) about 22,000;
 * 2x+ADAA (the lattice with ADAA1 on both substreams) 25,100 (SCREAM's + 2 %). The pedal
 * re-measures them (tools/measure_aa_modes.py / the slot-load meter) and the table follows. */
FROST_LOAD_LOOKUP static inline uint32_t frost_load_aa_delta(unsigned type,unsigned mode)
{
    if(type>=FROST_EFFECTS)return 0;
    if(type==FROST_TS808_OPNR){if(mode==1u)return 20u;if(mode==2u)return 220u;if(mode==3u)return 251u;return 0u;}
    if(mode==1u)return frost_load_aa_2x[type];
    if(mode==2u)return frost_load_aa_4x[type];
    return 0;
}
/* Cost, in hundreds of cycles, of type at mode (FROST_LOAD_MODE_UNKNOWN or out of range = the table's default). In
 * the cold tail with frost_load_mode_param (FROST_LOAD_LOOKUP): outlining it in DSP .text shifted the boot layout. */
FROST_LOAD_LOOKUP static inline uint32_t frost_load_mode_cost(unsigned type,unsigned mode)
{
    if(type==FROST_WHAMMY && mode<7u)return frost_load_whammy_interval[mode];
    if(type==FROST_HARMNY && mode<6u)return frost_load_harmny_voice[mode];
    if(type==FROST_KLON && mode<11u)return frost_load_horse_os[mode];
    if(type==FROST_NAM && mode==1u)return FROST_LOAD_HUNDREDS(FROST_LOAD_NAM_SHAPED);
    {uint32_t aa=frost_load_aa_delta(type,mode);if(aa!=0u)return FROST_LOAD_HUNDREDS(frost_load_cost[type])+aa;}   /* AA (2026-12-29): the table is in cycles; the delta in hundreds */
#if defined(FROST_OVERLAYS) && defined(__arm__) && defined(GP5_FIRMWARE)
    return type==FROST_RV6 && mode<4u?frost_load_rv6_ram[mode]:type==FROST_SHIMMER && mode<2u?frost_load_shimmer_ram[mode]:type==FROST_REVERB && mode<2u?frost_load_reverb_ram[mode]:type==FROST_REVERSE && mode<2u?frost_load_reverse_ram[mode]:type==FROST_TAPE && mode<2u?frost_load_tape_ram[mode]:type==FROST_VERBITY2 && mode<2u?frost_load_verbity2_ram[mode]:type==FROST_LOFI && mode<2u?frost_load_lofi_ram[mode]:type==FROST_CLEARCOAT && mode<2u?frost_load_clearcoat_ram[mode]:(type==FROST_DUALECHO || type==FROST_GRAIN) && mode<2u?frost_load_dualecho_ram[mode]:frost_load_cost_ram[type];
#else
    return FROST_LOAD_HUNDREDS(type==FROST_RV6 && mode<4u?frost_load_rv6_mode[mode]:type==FROST_SHIMMER && mode<2u?frost_load_shimmer_quality[mode]:type==FROST_REVERB && mode<2u?frost_load_reverb_quality[mode]:type==FROST_REVERSE && mode<2u?frost_load_reverse_quality[mode]:type==FROST_TAPE && mode<2u?frost_load_tape_quality[mode]:type==FROST_VERBITY2 && mode<2u?frost_load_verbity2_quality[mode]:type==FROST_LOFI && mode<2u?frost_load_lofi_quality[mode]:type==FROST_CLEARCOAT && mode<2u?frost_load_clearcoat_quality[mode]:(type==FROST_DUALECHO || type==FROST_GRAIN) && mode<2u?frost_load_dualecho_quality[mode]:frost_load_cost[type]);
#endif
}
/* modes[i]: SPACE MODE / NAM or SHIMMER QUALITY of slot i (FROST_LOAD_MODE_UNKNOWN = the default cost); may be NULL. */
/* In hundreds of cycles. */
uint32_t frost_load_estimate_modes(const unsigned *types,const unsigned *modes);
FROST_LARGE_ONLY uint32_t frost_load_estimate_modes(const unsigned *types,const unsigned *modes)
{
    unsigned i;uint32_t sum=FROST_LOAD_HUNDREDS(FROST_LOAD_BASE_CYCLES);
    for(i=0;i<FROST_SLOTS;++i)if(types[i]<FROST_EFFECTS)
        sum+=frost_load_mode_cost(types[i],modes?modes[i]:FROST_LOAD_MODE_UNKNOWN);
    return sum;
}
static inline uint32_t frost_load_estimate(const unsigned *types){return frost_load_estimate_modes(types,0)*100u;}
static inline int frost_load_fits(const unsigned *types){return frost_load_estimate(types)<=FROST_LOAD_BUDGET_CYCLES;}
/* LARGE when not inlined (Os outlines them once several callers use them): the resident
 * DSP flash is full (2026-12-10, 22eed33 had ~100 bytes left). Placement only. */
FROST_LARGE_ONLY static inline int frost_load_fits_modes(const unsigned *types,const unsigned *modes)
{return frost_load_estimate_modes(types,modes)<=FROST_LOAD_BUDGET_CYCLES/100u;}
#endif
