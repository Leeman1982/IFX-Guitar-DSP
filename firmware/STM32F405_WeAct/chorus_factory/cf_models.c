#include "chorus_factory.h"

/*
 * The units.  Every number is tagged with where it comes from:
 *   [SCH] read from the service schematic     [PUB] published measurement/analysis
 *   [EST] no source found: an estimate
 * README.md lists the sources.  Delay = stages / (2 * clock).
 */
#define SAME        { 0, 0, 0, 0 }
#define ONES        { 1, 1, 1, 1 }
#define WET1        { 1, 0, 0, 0 }
#define INV1        { -1, 0, 0, 0 }
#define NONE        { 0, 0, 0, 0 }
#define FIXED(hz)   .rateLo = hz, .rateHi = hz
#define POT(a, b)   .rateLo = a, .rateHi = b

/* Boss CE-1, 1976.  MN3002 (512 stages), clock 60-200 kHz = 1.28-4.27 ms,
 * triangle 2.4 s-325 ms, vibrato sine 325-90 ms [PUB: service notes].  Stereo
 * jacks: one dry, one wet [PUB].  The input stage (EQ_CE1_PRE) feeds both. */
static const cf_mode ce1[] = {
    { "CHORUS", CF_TRI, CF_LAW_DELAY, POT(0.417f, 3.08f), .dLo = 1.28f, .dHi = 4.27f, .depthPot = true,
      .phase = SAME, .slowGain = ONES, .dryL = 1, .dryR = 0, .wetL = NONE, .wetR = WET1, .monoSum = 1,
      .knob = { 0.25f, 0.5f, 0.5f } },
    { "VIBRATO", CF_SINE, CF_LAW_DELAY, POT(3.08f, 11.1f), .dLo = 1.28f, .dHi = 4.27f, .depthPot = true,
      .phase = SAME, .slowGain = ONES, .dryL = 0, .dryR = 0, .wetL = WET1, .wetR = WET1,
      .knob = { 0.4f, 0.12f, 0.5f } },
};

/* Boss CE-2, 1979.  MN3007 (1024), clock centred on 110 kHz, full sweep 3.7-6.2 ms,
 * triangle 0.3-3.5 Hz, linear pot; pre/de-emphasis and filters from the parts list
 * [PUB].  The original is mono; STEREO uses the CE-3's dry+wet / dry-wet wiring [PUB].
 * CE-2B: same circuit, wet high-pass at 40 Hz [PUB]. */
#define CE2_COMMON  CF_TRI, CF_LAW_CLOCK, POT(0.3f, 3.5f), .rateLin = true, .dLo = 3.7f, .dHi = 6.2f, \
      .depthPot = true, .phase = SAME, .slowGain = ONES, .dryL = 1, .dryR = 1, .wetL = WET1, .wetR = INV1, \
      .knob = { 0.15f, 0.6f, 0.5f }
static const cf_mode ce2[] = {
    { "CE-2",  CE2_COMMON, .eqDe = CF_EQ_CE2_DE },
    { "CE-2B", CE2_COMMON, .eqDe = CF_EQ_CE2B_DE },
};

/* Roland SDD-320 Dimension D, 1979.  Two MN3007 with NE570 companders, one
 * triangle LFO, second line inverted.  Period 4 s (modes 1, 2) / 2 s (3, 4), all
 * filters, mix resistors and the -10 dB own-side pad of mode 4 [SCH]; delay
 * centre and swing per mode [PUB]. */
#define DIM(nm, hz, c, sw, pad) \
    { nm, CF_TRI, CF_LAW_DELAY, FIXED(hz), .dLo = (c) - (sw), .dHi = (c) + (sw), .phase = { 0, 0.5f, 0, 0 }, \
      .slowGain = ONES, .ownPad = pad, .eqDe = CF_EQ_DIM_DE, .knob = { 0.5f, 0.5f, 0.5f } }
static const cf_mode dimd[] = {
    DIM("MODE 1", 0.25f, 10.0f, 2.0f, 0.99f), DIM("MODE 2", 0.25f, 7.5f, 2.5f, 0.99f),
    DIM("MODE 3", 0.50f, 7.5f, 1.5f, 0.99f),  DIM("MODE 4", 0.50f, 7.5f, 1.5f, 0.31f),
};

/* Roland JC-120.  MN3002, triangle, fixed chorus, one speaker dry and one wet
 * [PUB]; it shares the CE-1's circuit family.  Rate and depth numbers [EST]. */
static const cf_mode jc120[] = {
    { "CHORUS", CF_TRI, CF_LAW_DELAY, FIXED(0.95f), .dLo = 2.4f, .dHi = 4.0f, .phase = SAME, .slowGain = ONES,
      .dryL = 1, .dryR = 0, .wetL = NONE, .wetR = WET1, .monoSum = 1, .knob = { 0.5f, 0.5f, 0.5f } },
    { "VIBRATO", CF_TRI, CF_LAW_DELAY, POT(3.0f, 11.0f), .dLo = 1.28f, .dHi = 4.27f, .depthPot = true,
      .phase = SAME, .slowGain = ONES, .wetL = WET1, .wetR = WET1, .knob = { 0.3f, 0.12f, 0.5f } },
};

/* Roland Juno-60 / Juno-6 / JX-3P.  Two MN3009 (256 stages), one LFO, right line
 * inverted; I+II is fast, shallow and not inverted (so mono).  Juno-60 rates and
 * delays measured, Juno-6 rates from its service notes, JX-3P 0.25 Hz [PUB].
 * Filters [PUB].  JX-3P delay range assumed equal to the Juno's [EST]. */
#define JUNO(nm, shp, hz, a, b, ph) \
    { nm, shp, CF_LAW_DELAY, FIXED(hz), .dLo = a, .dHi = b, .phase = { 0, ph, 0, 0 }, .slowGain = ONES, \
      .dryL = 1, .dryR = 1, .wetL = { 0.83f, 0, 0, 0 }, .wetR = { 0, 0.83f, 0, 0 }, .knob = { 0.5f, 0.5f, 0.5f } }
static const cf_mode juno[] = {
    JUNO("60: I",    CF_TRI,  0.513f, 1.66f, 5.35f, 0.5f),
    JUNO("60: II",   CF_TRI,  0.863f, 1.66f, 5.35f, 0.5f),
    JUNO("60: I+II", CF_SINE, 9.75f,  3.30f, 3.70f, 0.0f),
    JUNO("6: I",     CF_TRI,  0.40f,  1.66f, 5.35f, 0.5f),
    JUNO("6: II",    CF_TRI,  0.67f,  1.66f, 5.35f, 0.5f),
    JUNO("6: I+II",  CF_SINE, 8.06f,  3.04f, 3.97f, 0.0f),
    JUNO("JX-3P",    CF_TRI,  0.25f,  1.66f, 5.35f, 0.5f),
};

/* EHX Small Clone.  MN3007 clocked by a CD4047, two-position depth switch [PUB];
 * clock 45-60 kHz (8.5-11.3 ms) from one builder's recollection [PUB, weak].
 * Rate range, shallow depth and filters [EST].  Mono original: CE-3 style stereo. */
#define SCLONE(nm, a, b) \
    { nm, CF_TRI, CF_LAW_CLOCK, POT(0.2f, 5.0f), .dLo = a, .dHi = b, .phase = SAME, .slowGain = ONES, \
      .dryL = 1, .dryR = 1, .wetL = WET1, .wetR = INV1, .knob = { 0.4f, 0.5f, 0.5f } }
static const cf_mode sclone[] = { SCLONE("DEEP", 8.5f, 11.3f), SCLONE("SHALLOW", 9.25f, 10.3f) };

/* TC Electronic SCF.  Speed 0.1-10 Hz, delay up to 15 ms, 2:1 compander, wet
 * signal phase-reversed between the two outputs [PUB: owner's manual].  BBD type
 * and the delay window of each mode [EST].  PITCH is wet only; both sides are
 * given the same polarity here so it survives a mono sum. */
static const cf_mode scf[] = {
    { "CHORUS", CF_TRI, CF_LAW_DELAY, POT(0.1f, 10.0f), .dLo = 3.0f, .dHi = 12.0f, .depthPot = true, .phase = SAME,
      .slowGain = ONES, .dryL = 1, .dryR = 1, .wetL = WET1, .wetR = INV1, .knob = { 0.35f, 0.3f, 0.5f } },
    { "PITCH", CF_TRI, CF_LAW_DELAY, POT(0.1f, 10.0f), .dLo = 3.0f, .dHi = 12.0f, .depthPot = true, .phase = SAME,
      .slowGain = ONES, .wetL = WET1, .wetR = WET1, .knob = { 0.8f, 0.06f, 0.5f } },
    { "FLANGE", CF_TRI, CF_LAW_DELAY, POT(0.1f, 10.0f), .dLo = 1.1f, .dHi = 7.0f, .depthPot = true, .phase = SAME,
      .slowGain = ONES, .dryL = 1, .dryR = 1, .wetL = WET1, .wetR = INV1, .feedback = 0.6f, .knob = { 0.15f, 0.7f, 0.5f } },
};

/* Arion SCH-1.  MN3207 (1024) + MN3102, sweep 1.8 s-90 ms = 0.56-11 Hz [PUB].
 * Delay window, filters and output polarity [EST]. */
static const cf_mode sch1[] = {
    { "STEREO", CF_TRI, CF_LAW_CLOCK, POT(0.556f, 11.1f), .dLo = 2.8f, .dHi = 6.5f, .depthPot = true, .phase = SAME,
      .slowGain = ONES, .dryL = 1, .dryR = 1, .wetL = WET1, .wetR = INV1, .knob = { 0.2f, 0.4f, 0.5f } },
    { "WET ONLY", CF_TRI, CF_LAW_CLOCK, POT(0.556f, 11.1f), .dLo = 2.8f, .dHi = 6.5f, .depthPot = true, .phase = SAME,
      .slowGain = ONES, .wetL = WET1, .wetR = WET1, .knob = { 0.75f, 0.12f, 0.5f } },
};

/* Dytronics / Songbird Tri Stereo Chorus.  Three MN3007 lines [PUB, forum], three
 * LFO phases with a slow 0.25 Hz + fast 5.5 Hz pair in the preset mode [PUB, weak].
 * Delays, depths and panning [EST]: line 1 left, 2 centre, 3 right. */
#define TRI3 { 0, 1.0f / 3, 2.0f / 3, 0 }
static const cf_mode tri[] = {
    { "PRESET", CF_SINE, CF_LAW_DELAY, FIXED(0.25f), .dLo = 5.5f, .dHi = 9.5f, .phase = TRI3, .slowGain = ONES,
      .fastHz = 5.5f, .fastMs = 0.10f, .fastGain = ONES, .fastPhase = TRI3,
      .dryL = 0.7f, .dryR = 0.7f, .wetL = { 0.8f, 0.55f, 0, 0 }, .wetR = { 0, 0.55f, 0.8f, 0 }, .knob = { 0.5f, 0.5f, 0.5f } },
    { "MANUAL", CF_SINE, CF_LAW_DELAY, POT(0.1f, 8.0f), .dLo = 5.5f, .dHi = 9.5f, .depthPot = true, .phase = TRI3,
      .slowGain = ONES, .dryL = 0.7f, .dryR = 0.7f, .wetL = { 0.8f, 0.55f, 0, 0 }, .wetR = { 0, 0.55f, 0.8f, 0 },
      .knob = { 0.35f, 0.6f, 0.5f } },
};

/* Roland RS-202 string machine.  Three MN3002, LFOs at 0.66 and 6.25 Hz, 120
 * degrees apart, no dry signal; "chorus fast" drops the slow LFO [PUB].
 * Delays and depths [EST].  Mono original, panned left / centre / right here. */
#define E202(nm, slow) \
    { nm, CF_SINE, CF_LAW_DELAY, FIXED(0.66f), .dLo = 2.8f, .dHi = 5.2f, .phase = TRI3, .slowGain = { slow, slow, slow, 0 }, \
      .fastHz = 6.25f, .fastMs = 0.16f, .fastGain = ONES, .fastPhase = TRI3, \
      .wetL = { 0.85f, 0.6f, 0, 0 }, .wetR = { 0, 0.6f, 0.85f, 0 }, .monoSum = 0.7f, .knob = { 0.5f, 0.5f, 0.5f } }
static const cf_mode rs202[] = { E202("ENSEMBLE", 1), E202("FAST", 0) };

/* Roland RS-505 / RS-09.  Four SAD512D lines: slow triangle on 1 and 3, slow +
 * fast sine on 2 and 4; 1+2 left, 3+4 right; each side has its own pair of free
 * running LFOs [PUB].  Delays and depths [EST]. */
#define E4(nm, s1, f1, s2, f2) \
    { nm, CF_TRI, CF_LAW_DELAY, FIXED(s1), .slowHz2 = s2, .fastHz2 = f2, .dLo = 2.6f, .dHi = 5.8f, .phase = SAME, \
      .slowGain = ONES, .fastHz = f1, .fastMs = 0.16f, .fastGain = { 0, 1, 0, 1 }, .fastPhase = SAME, \
      .wetL = { 0.75f, 0.75f, 0, 0 }, .wetR = { 0, 0, 0.75f, 0.75f }, .monoSum = 0.7f, .knob = { 0.5f, 0.5f, 0.5f } }
static const cf_mode rs505[] = { E4("RS-505", 0.17f, 6.25f, 0.14f, 5.5f), E4("RS-09", 0.15f, 4.7f, 0.18f, 5.9f) };

/* Shin-ei Uni-Vibe.  Not a delay: four all-pass stages with photocells around a
 * pulsing lamp.  Included because it was sold with a "chorus" switch.  Four
 * mismatched stages [PUB]; capacitor values, photocell range and lamp lag from
 * general knowledge of the circuit, not checked against a schematic [EST]. */
static const cf_mode vibe[] = {
    { "CHORUS", CF_SINE, CF_LAW_DELAY, POT(0.8f, 9.0f), .depthPot = true, .dryL = 0.7f, .dryR = 0.7f,
      .wetL = { 0.7f, 0, 0, 0 }, .wetR = { -0.7f, 0, 0, 0 }, .knob = { 0.25f, 0.75f, 0.5f } },
    { "VIBRATO", CF_SINE, CF_LAW_DELAY, POT(0.8f, 9.0f), .depthPot = true,
      .wetL = WET1, .wetR = WET1, .knob = { 0.75f, 0.75f, 0.5f } },
};

#define UNIT(nm, tp, ln, st, bf, all, pre, cmp, sw, tr, arr) \
    { nm, tp, ln, sizeof(arr) / sizeof(arr[0]), st, CF_BF_##bf##_IN, CF_BF_##bf##_OUT, all, pre, cmp, sw, tr, arr }
const cf_unit CF_UNITS[CF_UNIT_COUNT] = {
    [CF_CE1]        = UNIT("CE-1",       CF_TOPO_MATRIX,    1,  512, CE1,    CF_EQ_CE1_PRE, CF_EQ_FLAT,    false, 1.0f,  1.00f, ce1),
    [CF_CE2]        = UNIT("CE-2",       CF_TOPO_MATRIX,    1, 1024, CE2,    CF_EQ_FLAT,    CF_EQ_CE2_PRE, false, 1.67f, 0.82f, ce2),
    [CF_DIMD]       = UNIT("DIM-D",      CF_TOPO_DIMENSION, 2, 1024, DIM,    CF_EQ_FLAT,    CF_EQ_DIM_PRE, true,  2.5f,  0.68f, dimd),
    [CF_JC120]      = UNIT("JC-120",     CF_TOPO_MATRIX,    1,  512, CE1,    CF_EQ_FLAT,    CF_EQ_FLAT,    false, 1.67f, 1.00f, jc120),
    [CF_JUNO]       = UNIT("JUNO",       CF_TOPO_MATRIX,    2,  256, JUNO,   CF_EQ_FLAT,    CF_EQ_FLAT,    false, 2.5f,  0.90f, juno),
    [CF_SMALLCLONE] = UNIT("SMALLCLONE", CF_TOPO_MATRIX,    1, 1024, SCLONE, CF_EQ_FLAT,    CF_EQ_FLAT,    false, 1.67f, 0.80f, sclone),
    [CF_SCF]        = UNIT("TC SCF",     CF_TOPO_MATRIX,    1, 1024, SCF,    CF_EQ_FLAT,    CF_EQ_FLAT,    true,  2.5f,  0.80f, scf),
    [CF_SCH1]       = UNIT("SCH-1",      CF_TOPO_MATRIX,    1, 1024, ARION,  CF_EQ_FLAT,    CF_EQ_FLAT,    false, 1.0f,  0.82f, sch1),
    [CF_TRISTEREO]  = UNIT("TRI-STEREO", CF_TOPO_MATRIX,    3, 1024, TRI,    CF_EQ_FLAT,    CF_EQ_FLAT,    false, 2.5f,  0.95f, tri),
    [CF_RS202]      = UNIT("RS-202",     CF_TOPO_MATRIX,    3,  512, STRING, CF_EQ_FLAT,    CF_EQ_FLAT,    false, 2.5f,  0.85f, rs202),
    [CF_RS505]      = UNIT("RS-505",     CF_TOPO_MATRIX,    4,  512, STRING, CF_EQ_FLAT,    CF_EQ_FLAT,    false, 2.5f,  0.75f, rs505),
    [CF_UNIVIBE]    = UNIT("UNI-VIBE",   CF_TOPO_VIBE,      0,    0, CE1,    CF_EQ_FLAT,    CF_EQ_FLAT,    false, 2.0f,  1.00f, vibe),
};
