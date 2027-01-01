#ifndef CLEAN_FACTORY_H
#define CLEAN_FACTORY_H
/*
 * 80s Clean Factory: compressor > chorus > delay > reverb, mono in, stereo out.
 *
 *   CL_Init(&cl);
 *   CL_Set(&cl, P_DLY_MS, 375);      main loop: any parameter, any time
 *   CL_Service(&cl);                 main loop, often (builds chorus tables)
 *   CL_Process(&cl, in, l, r, 64);   audio interrupt
 */
#include "chorus_factory.h"
#include "cl_comp.h"
#include "cl_echo.h"
#include "cl_verb.h"
#include "ifx_bf_math.h"               /* half-band filters */
#ifdef __cplusplus
extern "C" {
#endif

/* Knobs are 0..200.  Delay time and pre-delay are ms, decay is 0.1 s. */
enum { P_CMP_ON, P_CMP_TYPE, P_CMP_AMT, P_CMP_LVL,
       P_CHO_ON, P_CHO_TYPE, P_CHO_RATE, P_CHO_DEPTH, P_CHO_MIX,
       P_DLY_ON, P_DLY_TYPE, P_DLY_MS, P_DLY_NOTE, P_DLY_FB, P_DLY_MOD, P_DLY_MIX,
       P_REV_ON, P_REV_TYPE, P_REV_DECAY, P_REV_TONE, P_REV_PRE, P_REV_MIX, P_COUNT };
typedef struct { uint16_t min, max, step; } cl_range;
extern const cl_range CL_RANGE[P_COUNT];

#define CL_CHORUSES 8
typedef struct { const char *name; uint8_t unit, mode; } cl_chorus;
extern const cl_chorus CL_CHORUS[CL_CHORUSES];
extern const char *const CL_COMP_NAME[CL_COMPS], *const CL_ECHO_NAME[CL_ECHOES], *const CL_VERB_NAME[CL_VERBS];

#define CL_PRESETS 8
typedef struct { const char *name; uint16_t p[P_COUNT]; } cl_preset;
extern const cl_preset CL_PRESET[CL_PRESETS];

typedef struct {
    ChorusFactory cho;
    cl_comp comp;
    cl_echo *echo;                     /* large: these two live in DMA-capable SRAM */
    cl_verb *verb;
    uint16_t p[P_COUNT];
    volatile bool bypass, mono;
    volatile float level, dlyMix, revMix;
    volatile bool dlyOn, revOn, shed;  /* shed: reverb dropped because the CPU was overloaded */
    /* audio side */
    float lvl, dm, rm, feed, monoMix;
    bool echoIdle, verbIdle;
    uint8_t hot;
    bf_halfband hb[3];                 /* down, up L, up R */
} CleanFactory;

void CL_Init(CleanFactory *c, cl_echo *echo, cl_verb *verb);
void CL_Set(CleanFactory *c, int param, int value);
void CL_Load(CleanFactory *c, const uint16_t p[P_COUNT]);
void CL_SetLevelDb(CleanFactory *c, float dB);
void CL_SetBypass(CleanFactory *c, bool on);        /* echoes and reverb ring out */
void CL_SetMono(CleanFactory *c, bool on);
void CL_Service(CleanFactory *c);
/* Call after each block with the share of its time used.  Ten blocks in a row above
 * 97 % would freeze the menu, so the reverb is dropped until CL_Set is next called. */
void CL_ReportLoad(CleanFactory *c, float load);
void CL_Process(CleanFactory *c, const float *in, float *left, float *right, int n);   /* n: multiple of 16 */
float CL_ToneHz(int knob);
#ifdef __cplusplus
}
#endif
#endif
