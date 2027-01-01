/* Host access to the 80s Clean Factory for test.py (compiled as a shared library). */
#include "clean_factory.h"
#include "cl_util.h"
#include <string.h>
static CleanFactory cl; static cl_echo echo; static cl_verb verb; static cl_comp comp;
void t_init(void) { CL_Init(&cl, &echo, &verb); float z[64] = { 0 }, a[64], b[64]; for (int i = 0; i < 40; i++) { CL_Service(&cl); CL_Process(&cl, z, a, b, 64); } }
void t_set(int p, int v) { CL_Set(&cl, p, v); }
void t_load(int i) { CL_Load(&cl, CL_PRESET[i].p); }
void t_flags(int bypass, int mono) { CL_SetBypass(&cl, bypass); CL_SetMono(&cl, mono); }
void t_run(const float *in, float *l, float *r, int n) { for (int i = 0; i + 64 <= n; i += 64) { CL_Service(&cl); CL_Process(&cl, in + i, l + i, r + i, 64); } }
void t_comp(int type, float amt, const float *in, float *out, int n) {
    cl_comp_init(&comp); comp.type = (uint8_t)type; comp.amount = comp.amt = amt; comp.on = true;
    float z[16] = { 0 }, y[16];
    for (int i = 0; i < 3000 * 6; i++) cl_comp_run(&comp, z, y, 16);
    for (int i = 0; i + 16 <= n; i += 16) cl_comp_run(&comp, in + i, out + i, 16);
}
void t_echo(int type, float ms, float fb, float mod, const float *in, float *l, float *r, int n) {
    cl_echo_init(&echo); echo.type = echo.cur = (uint8_t)type; echo.ms = ms; echo.fb = fb; echo.mod = mod; echo.mute = 1;
    for (int i = 0; i + 8 <= n; i += 8) cl_echo_run(&echo, in + i, l + i, r + i, 8);
}
void t_verb(int type, float sec, float tone, float pre, const float *in, float *l, float *r, int n) {
    cl_verb_init(&verb); verb.type = verb.cur = (uint8_t)type; verb.seconds = sec; verb.toneHz = tone; verb.preMs = pre; cl_verb_clear(&verb); verb.mute = 1;
    for (int i = 0; i + 8 <= n; i += 8) cl_verb_run(&verb, in + i, l + i, r + i);
}
const char *t_preset(int i) { return CL_PRESET[i].name; }
int t_presets(void) { return CL_PRESETS; }
int t_range(int p, int w) { return w == 0 ? CL_RANGE[p].min : CL_RANGE[p].max; }
int t_sizes(int i) { return i == 0 ? (int)sizeof(CleanFactory) : i == 1 ? (int)sizeof(cl_echo) : (int)sizeof(cl_verb); }
void t_cold(void) { CL_Init(&cl, &echo, &verb); }
void t_report(float load, int blocks) { while (blocks--) CL_ReportLoad(&cl, load); }
