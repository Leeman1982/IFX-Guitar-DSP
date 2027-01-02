/* Host access to Ultimate Factory for test.py (compiled as a shared library). */
#include "ultimate.h"
#include <string.h>
static UltimateFactory uf; static uf_echo echo, e1; static uf_verb verb, v1; static uf_cab cab; static uf_mod mod;
void t_init(void) { UF_Init(&uf, &echo, &verb, &cab); }
void t_set(int p, int v) { UF_Set(&uf, p, v); }
int  t_get(int p) { return uf.p[p]; }
void t_load(int i) { UF_Load(&uf, UF_PRESET[i].p); }
void t_out(int mode) { UF_SetOut(&uf, mode); }
void t_bypass(int on) { UF_SetBypass(&uf, on); }
void t_freeze(int on) { UF_SetFreeze(&uf, on); }
void t_tuner(int on) { UF_SetTuner(&uf, on); }
float t_tunerhz(void) { return UF_TunerHz(&uf); }
void t_level(float dB) { UF_SetLevelDb(&uf, dB); }
void t_input(float dB) { UF_SetInputDb(&uf, dB); }
float t_peak(void) { return UF_InputPeak(&uf); }
int  t_shed(void) { return UF_Shed(&uf); }
void t_report(float load, int blocks) { while (blocks--) UF_ReportLoad(&uf, load); }
void t_service(void) { UF_Service(&uf); }
void t_sick(void) { uf.mod.ring[5] = 0; uf.sick = true; }
/* every `lazy` blocks the main loop gets a turn: 1 = always in time */
void t_run(const float *in, float *l, float *r, int n, int lazy) {
    for (int i = 0, b = 0; i + 64 <= n; i += 64, b++) { if (b % lazy == 0) UF_Service(&uf); UF_Process(&uf, in + i, l + i, r + i, 64); }
}
/* single sections */
void t_mod(int type, float rate, float depth, float mix, const float *in, float *l, float *r, float *m, int n, int warm) {
    static const float z[64]; float a[64], b[64], c[64];
    if (type >= 0) {
        uf_mod_init(&mod); mod.type = (uint8_t)type; mod.on = true; mod.knob[0] = rate; mod.knob[1] = depth; mod.knob[2] = mix;
        for (int i = 0; i < warm; i++) uf_mod_run(&mod, z, a, b, c, 64);
    }
    for (int i = 0; i + 64 <= n; i += 64) uf_mod_run(&mod, in + i, l + i, r + i, m + i, 64);
}
void t_echo(int type, float ms, float fb, float md, const float *in, float *l, float *r, int n, int freezeAt) {
    uf_echo_init(&e1); e1.type = (uint8_t)type; e1.restart = true; e1.mute = 0; e1.ms = ms; e1.fb = fb; e1.mod = md;
    static const float z[64]; float a[64], b[64];
    for (int i = 0; i < 20; i++) uf_echo_run(&e1, z, a, b, 64);
    for (int i = 0; i + 8 <= n; i += 8) { if (freezeAt >= 0) e1.freeze = i >= freezeAt; uf_echo_run(&e1, in + i, l + i, r + i, 8); }
}
void t_verb(int type, float sec, float tone, float pre, const float *in, float *l, float *r, int n, int freezeAt) {
    uf_verb_init(&v1); v1.type = (uint8_t)type; v1.restart = true; v1.mute = 0; v1.seconds = sec; v1.toneHz = tone; v1.preMs = pre;
    static const float z[8]; float a[8], b[8];
    for (int i = 0; i < 200; i++) uf_verb_run(&v1, z, a, b);
    v1.open = 1.0f; v1.ph = v1.mod[0] = v1.mod[1] = 0;          /* as a fresh cl_verb, to compare the two */
    for (int i = 0; i + 8 <= n; i += 8) { if (freezeAt >= 0) v1.freeze = i >= freezeAt; uf_verb_run(&v1, in + i, l + i, r + i); }
}
const char *t_name(int kind, int i) {
    return kind == 0 ? UF_PRESET[i].name : kind == 1 ? UF_CompName(i) : kind == 2 ? UF_DriveName(i) : kind == 3 ? UF_AmpName(i) : kind == 4 ? UF_CabName(i)
         : kind == 5 ? UF_ModName(i) : kind == 6 ? UF_EchoName(i) : UF_VerbName(i);
}
int t_preset(int i, int p) { return UF_PRESET[i].p[p]; }
int t_range(int p, int w) { return w == 0 ? UF_RANGE[p].min : w == 1 ? UF_RANGE[p].max : UF_RANGE[p].step; }
int t_sizes(int i) { return i == 0 ? (int)sizeof uf : i == 1 ? (int)sizeof echo : i == 2 ? (int)sizeof verb : (int)sizeof cab; }
float t_rate(int type, int k) { return UF_ModRateHz(type, k); }
float t_echomax(int type) { return UF_EchoMaxMs(type); }
void t_stock(int type, int *o) { uint16_t k[3]; UF_ModStock(type, k); for (int i = 0; i < 3; i++) o[i] = k[i]; }
