/* Noise gate.  It listens to the clean guitar (before compressor and distortion, where signal and hum are
 * furthest apart) and works in steps of 16 samples.  Threshold: peak level, dB below full scale. */
#include "uf_front.h"
#include "uf_front_dsp.h"
#include <string.h>
#define STEP (16.0f / UF_FS)
#define HOLD ((int)(0.03f / STEP))                                  /* longer than a period of the low B: no chatter */

void uf_gate_init(uf_gate *g) { memset(g, 0, sizeof *g); g->gain = 1.0f; g->open = 1e-3f; g->fall = 0.99f; }
void uf_gate_set(uf_gate *g, bool on, float dB, float release) {    /* single words: nothing can be half written */
    g->open = uf_db(uf_clamp(dB, -100.0f, 0.0f));
    g->fall = expf(-6.9f * STEP / (0.02f * expf(3.4f * uf_clamp(release, 0.0f, 1.0f))));        /* 20 ms .. 600 ms to -60 dB */
    g->on = on;
}
void uf_gate_run(uf_gate *g, const float *key, float *x, int n) {
    const bool on = g->on; const float open = g->open, fall = g->fall;
    for (; n >= 16; n -= 16, key += 16, x += 16) {
        float peak = 0.0f, g1 = g->gain; const float g0 = g1;
        if (on) for (int i = 0; i < 16; i++) { const float a = fabsf(key[i]); if (a > peak) peak = a; }
        if (!on || peak > open || (g->hold > 0 && peak > 0.5f * open)) g->hold = HOLD;           /* 6 dB of hysteresis */
        else if (g->hold > 0) g->hold--;
        if (g->hold > 0) g1 = uf_min(g1 + 0.34f, 1.0f);             /* open within 1 ms */
        else { g1 *= fall; if (g1 < 1e-4f) g1 = 0.0f; }
        g->gain = g1;
        if (g1 == 1.0f && g0 == 1.0f) continue;
        if (g1 == 0.0f && g0 == 0.0f) { memset(x, 0, 16 * sizeof *x); continue; }
        float v = g0; const float d = (g1 - g0) * 0.0625f;
        for (int i = 0; i < 16; i++) { v += d; x[i] *= v; }
    }
}
