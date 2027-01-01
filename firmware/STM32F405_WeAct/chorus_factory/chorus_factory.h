#ifndef CHORUS_FACTORY_H
#define CHORUS_FACTORY_H
/*
 * Chorus Factory: models of classic chorus units, mono in, stereo out.
 *
 *   CF_Init(&cf);
 *   CF_Select(&cf, CF_CE2, 0);                 main loop
 *   CF_SetKnob(&cf, CF_RATE, 0.4f);            main loop, 0..1; after CF_Select it
 *                                              applies to the new model only
 *   CF_Service(&cf);                           main loop, often: builds a newly
 *                                              selected model and hands it over
 *   CF_Process(&cf, in, left, right, n);       audio interrupt
 *
 * Portable C (no STM32 code); see README.md for the models and their sources.
 */
#include "cf_internal.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { CF_CE1, CF_CE2, CF_DIMD, CF_JC120, CF_JUNO, CF_SMALLCLONE, CF_SCF, CF_SCH1,
       CF_TRISTEREO, CF_RS202, CF_RS505, CF_UNIVIBE, CF_UNIT_COUNT };
enum { CF_RATE, CF_DEPTH, CF_EFFECT, CF_KNOBS };
#define CF_MAX_MODES 7

#define CF_GRID     128                /* sub-sample positions in the filter tables */
#define CF_TERMS    5                  /* 1 real pole + 2 complex pairs             */
#define CF_BUCKETS  512                /* 1024-stage BBD                            */
#define CF_CTRL     16                 /* samples per control step                  */

typedef struct {                       /* everything that depends on the selection  */
    const cf_unit *u;
    const cf_mode *m;
    float gin[CF_GRID][2 * CF_TERMS];  /* input filter, d samples after a sample    */
    float gout[CF_GRID][2 * CF_TERMS]; /* output filter, 1-d samples after a tick;
                                        * each term: value, step to the next row  */
    float xDecay[CF_TERMS], yDecay[CF_TERMS];
} cf_config;

typedef struct {
    float bucket[CF_BUCKETS];
    uint32_t pos;
    float y[CF_TERMS], last;
    float tNext, period;               /* time to next clock tick, tick spacing     */
    float env;                         /* expander level detector                   */
} cf_line;

typedef struct { float z1, z2; } cf_bqs;

typedef struct {
    cf_line line[CF_MAX_LINES];
    float x[CF_TERMS], fbk, compEnv;
    cf_bqs eqAll[2], eqPre[2], eqDe[4][2], own[2][2], cross[2][2], dry[2];
    float slow[2], fast[2];            /* LFO phases, cycles (lines 1-2, 3-4)       */
    float ap[4][2], apA[4], lamp;      /* Uni-Vibe                                  */
    float rateKnob, rateHz;            /* rate_hz() of the last knob position       */
    bool  primed;
} cf_state;

typedef struct {
    cf_config cfg[2];
    volatile uint8_t active, pending;
    uint8_t unit, mode, built[2];      /* requested / last built selection          */
    volatile float knob[CF_KNOBS], next[CF_KNOBS];   /* next: for the model being loaded */
    volatile float level, hiss;
    volatile bool bypass, mono;
    /* audio side */
    cf_state st;
    float k[CF_KNOBS], lvl, fade, monoMix;
    uint32_t rng;
} ChorusFactory;

void CF_Init(ChorusFactory *cf);
void CF_Select(ChorusFactory *cf, uint8_t unit, uint8_t mode);
void CF_Service(ChorusFactory *cf);
void CF_SetKnob(ChorusFactory *cf, int knob, float v01);
void CF_SetLevelDb(ChorusFactory *cf, float dB);      /* 0 dB = unity through the converters */
void CF_SetHiss(ChorusFactory *cf, float v01);        /* 1 = datasheet noise, 0 = silent     */
void CF_SetBypass(ChorusFactory *cf, bool on);
void CF_SetMono(ChorusFactory *cf, bool on);
void CF_Process(ChorusFactory *cf, const float *in, float *left, float *right, int n);

/* LFO rate in Hz for a knob position, for the display */
float CF_RateHz(uint8_t unit, uint8_t mode, float knob);

#ifdef __cplusplus
}
#endif
#endif
