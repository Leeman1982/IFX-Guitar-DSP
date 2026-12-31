#ifndef CF_INTERNAL_H
#define CF_INTERNAL_H
/* Chorus Factory: model description tables (cf_models.c, cf_tables.c). */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

#define CF_MAX_LINES 4

typedef struct { float re, im; } cf_cplx;

/* H(s) = r0/(s-p0) + sum over 2 pairs of [ r/(s-p) + conj ] , H(0) = 1 */
typedef struct { float r0, p0; cf_cplx r1, p1, r2, p2; } cf_bbd_filter;

enum { CF_BF_DIM_IN, CF_BF_DIM_OUT, CF_BF_CE2_IN, CF_BF_CE2_OUT, CF_BF_CE1_IN, CF_BF_CE1_OUT,
       CF_BF_JUNO_IN, CF_BF_JUNO_OUT, CF_BF_SCLONE_IN, CF_BF_SCLONE_OUT, CF_BF_SCF_IN, CF_BF_SCF_OUT,
       CF_BF_ARION_IN, CF_BF_ARION_OUT, CF_BF_TRI_IN, CF_BF_TRI_OUT, CF_BF_STRING_IN, CF_BF_STRING_OUT,
       CF_BF_COUNT };

typedef struct { float b0, b1, b2, a1, a2; } cf_biquad;
typedef struct { uint8_t n; cf_biquad s[2]; } cf_eq_def;
enum { CF_EQ_FLAT, CF_EQ_DIM_PRE, CF_EQ_DIM_DE, CF_EQ_DIM_OWN, CF_EQ_DIM_CROSS, CF_EQ_DIM_DRY,
       CF_EQ_CE2_PRE, CF_EQ_CE2_DE, CF_EQ_CE2B_DE, CF_EQ_CE1_PRE, CF_EQ_COUNT };

extern const cf_bbd_filter CF_BBD_FILTERS[CF_BF_COUNT];
extern const cf_eq_def     CF_EQS[CF_EQ_COUNT];

enum { CF_TOPO_MATRIX, CF_TOPO_DIMENSION, CF_TOPO_VIBE };
enum { CF_TRI, CF_SINE };
/* what the LFO moves linearly: the delay time, or the BBD clock frequency */
enum { CF_LAW_DELAY, CF_LAW_CLOCK };

typedef struct {
    const char *name;
    uint8_t shape, law;
    /* Rate knob.  hi > lo: a real pot from lo to hi (log, or linear if rateLin).
     * hi == lo: the hardware has a fixed rate; the knob trims it x1/4..x4 and
     * its centre position is exactly stock. */
    float rateLo, rateHi; bool rateLin;
    /* delay extremes in ms at full depth (pot units) or stock depth (fixed) */
    float dLo, dHi;
    bool  depthPot;                    /* false: knob centre = stock depth, x0..x2 */
    float phase[CF_MAX_LINES];         /* LFO phase per line, cycles                */
    float fastHz, fastMs;              /* second (sine) LFO of the ensembles        */
    float fastGain[CF_MAX_LINES], fastPhase[CF_MAX_LINES];
    float slowGain[CF_MAX_LINES];
    float slowHz2, fastHz2;            /* own LFOs for lines 3 and 4; 0 = shared    */
    float dryL, dryR, wetL[CF_MAX_LINES], wetR[CF_MAX_LINES];
    float monoSum;                     /* mono = monoSum*(L+R); 0: mono = L         */
    float ownPad;                      /* Dimension: gain of the own-side wet       */
    float feedback;                    /* at effect = stock                         */
    uint8_t eqDe;                      /* wet de-emphasis                           */
    float knob[3];                     /* default rate, depth, effect (0..1)        */
} cf_mode;

typedef struct {
    const char *name;
    uint8_t topo, lines, modes;
    uint16_t stages;
    uint8_t bfIn, bfOut, eqAll, eqPre;
    bool  compander;
    float swing;                       /* BBD clipping level, 1.0 = 1.5 V           */
    float trim;                        /* loudness match: about +1 dB over bypass   */
    const cf_mode *mode;
} cf_unit;

extern const cf_unit CF_UNITS[];

#ifdef __cplusplus
}
#endif
#endif
