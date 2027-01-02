/* The engine's state.  Included by ultimate.h, never on its own. */
#ifndef UF_ENGINE_H
#define UF_ENGINE_H
#include "uf_front.h"
#include "../clean_factory/cl_comp.h"
#include "uf_mod.h"
#include "uf_echo.h"
#include "uf_verb.h"
typedef struct { float x[5], y[5]; } uf_hband;          /* half-band filter, 48 <-> 24 kHz */
typedef struct {
    uint16_t p[P_COUNT];
    uf_gate gate; cl_comp comp; uf_drive drive; uf_amp amp; uf_tuner tuner; uf_mod mod;
    uf_echo *echo; uf_verb *verb; uf_cab *cab;         /* large: in .sram */
    /* main loop -> audio, single words */
    volatile bool bypass, tunerOn, dlyOn, revOn;
    volatile uint8_t out, frozen;                      /* frozen: 0, 1 = reverb holds, 2 = delay holds */
    volatile float level, trim, dlyMix, revMix;
    volatile bool loading, ducked;                     /* preset change: audio fades out, main loop applies, audio fades in */
    volatile bool sick;                                /* a NaN came out of the guitar side */
    volatile uint8_t shed;                             /* 1: no reverb, 2: no modulation either */
    volatile int16_t hot;
    volatile float peak;
    float tunerHz;
    uint16_t dirty;                                    /* main loop only: sections waiting for UF_Service */
    /* audio side */
    uint8_t outNow, hold, duckHold;
    bool echoIdle, verbIdle;
    volatile bool tuning;
    float lvl, trm, fx, duck, mute, dm, rm;
    uf_hband hb[3];                                     /* down, up left, up right */
} UltimateFactory;
#endif
