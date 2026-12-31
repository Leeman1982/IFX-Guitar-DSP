/* Host access to the Chorus Factory for test.py (compiled as a shared library). */
#include "../../firmware/STM32F405_WeAct/chorus_factory/chorus_factory.c"
#include <stdlib.h>

static ChorusFactory cf;
static cf_mode wet[2];

void t_open(int unit, int mode, float rate, float depth, float effect, int wetOnly, float hiss) {
    CF_Init(&cf);
    CF_Select(&cf, (uint8_t)unit, (uint8_t)mode);
    CF_Service(&cf);
    CF_SetKnob(&cf, CF_RATE, rate); CF_SetKnob(&cf, CF_DEPTH, depth); CF_SetKnob(&cf, CF_EFFECT, effect);
    CF_SetHiss(&cf, hiss);
    float z[64] = { 0 }, a[64], b[64];
    for (int i = 0; i < 40; i++) CF_Process(&cf, z, a, b, 64);
    if (wetOnly) {                      /* line 1 -> left, line 2 -> right, no dry */
        wet[0] = *cf.cfg[cf.active].m;
        wet[0].dryL = wet[0].dryR = 0;
        for (int i = 0; i < 4; i++) { wet[0].wetL[i] = i == 0; wet[0].wetR[i] = i == (wetOnly - 1); }
        cf.cfg[cf.active].m = &wet[0];
    }
}
void t_knobs(float r, float d, float e) { CF_SetKnob(&cf, 0, r); CF_SetKnob(&cf, 1, d); CF_SetKnob(&cf, 2, e); }
void t_select(int u, int m) { CF_Select(&cf, (uint8_t)u, (uint8_t)m); }
void t_flags(int bypass, int mono) { CF_SetBypass(&cf, bypass); CF_SetMono(&cf, mono); }
void t_run(const float *in, float *l, float *r, int n) {
    for (int i = 0; i < n; i += 64) { CF_Service(&cf); CF_Process(&cf, in + i, l + i, r + i, n - i < 64 ? n - i : 64); }
}
void t_fresh(void) { CF_Init(&cf); }
void t_service(void) { CF_Service(&cf); }
int t_units(void) { return CF_UNIT_COUNT; }
int t_modes(int u) { return CF_UNITS[u].modes; }
int t_lines(int u) { return CF_UNITS[u].lines; }
int t_topo(int u) { return CF_UNITS[u].topo; }
const char *t_name(int u, int m) { return m < 0 ? CF_UNITS[u].name : CF_UNITS[u].mode[m].name; }
void t_mode(int u, int m, float *o) {
    const cf_mode *k = &CF_UNITS[u].mode[m];
    o[0] = k->dLo; o[1] = k->dHi; o[2] = k->rateLo; o[3] = k->rateHi; o[4] = k->depthPot; o[5] = CF_UNITS[u].stages;
    o[6] = k->knob[0]; o[7] = k->knob[1]; o[8] = k->knob[2]; o[9] = k->law; o[10] = k->fastMs; o[11] = CF_UNITS[u].compander;
}
float t_trim(int u) { return CF_UNITS[u].trim; }
int t_size(void) { return (int)sizeof(ChorusFactory); }
