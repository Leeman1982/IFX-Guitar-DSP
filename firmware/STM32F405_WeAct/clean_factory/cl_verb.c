#include "cl_verb.h"
#include "cl_util.h"
#include "ifx_mix.h"
#include <string.h>

#define DAT_FS   29761.0f
#define IN_GAIN  0.5f                  /* headroom in the int16 lines */
#define PRE_MAX  100.0f                /* ms */
#define EARLY    80.0f                 /* ms of early reflections behind the pre-delay */

/* Programs in the style of the early-80s digital reverbs.  What each one is for
 * comes from the AMS RMX16 manual [PUB]; sizes and levels are estimates [EST]. */
typedef struct { float size, diff1, diff2, early, late, mod, loop, extra; } prog;
static const prog P[CL_VERBS] = {
    /*             size   diffusion     early late  mod   loop, extra: decay time fit, checked in test.py */
    [CL_PLATE]  = { 0.80f, 0.75f, 0.625f, 0.0f, 1.00f, 1.0f, 0.217f, 0.24f },   /* dense at once, even decay        */
    [CL_HALL]   = { 1.00f, 0.70f, 0.600f, 0.8f, 0.85f, 1.3f, 0.272f, 0.24f },   /* strong early reflections (HALL C1) */
    [CL_ROOM]   = { 0.36f, 0.65f, 0.550f, 1.0f, 0.80f, 0.6f, 0.098f, 0.14f },   /* coloured, keep it short (ROOM A1) */
    [CL_NONLIN] = { 1.00f, 0.75f, 0.625f, 0.0f, 1.00f, 0.0f, 0.0f, 0.0f },     /* level, then gone (NONLIN 2)      */
};
/* early reflections: ms and gain, left / right */
static const float E_MS[2][5] = { { 9.1f, 19.7f, 31.3f, 47.9f, 71.0f }, { 12.7f, 23.9f, 37.1f, 55.3f, 78.1f } };
static const int32_t E_G[5] = { 563, -461, 389, -307, 225 };         /* / 1024 */
/* NONLIN taps over the gate, 0..1 */
#define NL 14
static const float N_T[2][NL] = {
    { 0.012f, 0.071f, 0.155f, 0.213f, 0.297f, 0.361f, 0.442f, 0.508f, 0.583f, 0.661f, 0.727f, 0.806f, 0.889f, 0.965f },
    { 0.031f, 0.098f, 0.137f, 0.242f, 0.271f, 0.389f, 0.418f, 0.533f, 0.559f, 0.684f, 0.752f, 0.781f, 0.913f, 0.988f } };
static const int8_t N_S[2][NL] = { { 1, -1, 1, 1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1 }, { 1, 1, -1, 1, -1, -1, 1, -1, 1, 1, -1, 1, 1, -1 } };

#define N 8                            /* block; every line is longer than this */
static inline int16_t f16(float x) {
#if defined(__ARM_FEATURE_SAT) && __ARM_FEATURE_SAT
    return (int16_t)__ssat((int32_t)x, 16);
#else
    return (int16_t)(x > 32767.0f ? 32767.0f : x < -32768.0f ? -32768.0f : x);
#endif
}
/* Blocks are N samples.  `w` is where the block about to be (or just) written starts;
 * d = how long ago, counted from there.  A run that wraps is handled by the second loop. */
#define RUN(v, l, d, op) do {                                                          \
        int32_t i_ = (int32_t)(l)->idx - (int32_t)(d); if (i_ < 0) i_ += (l)->len;      \
        const int16_t *p_ = (v)->pool + (l)->off + i_;                                  \
        int m_ = (l)->len - i_, k = 0; if (m_ > N) m_ = N;                              \
        for (; k < m_; k++) { const int16_t q = *p_++; op; }                            \
        for (p_ = (v)->pool + (l)->off; k < N; k++) { const int16_t q = *p_++; op; }    \
    } while (0)
static inline void oldest(const cl_verb *v, const cl_line *l, float *o) { RUN(v, l, l->len, o[k] = (float)q); }
static inline void tap_add(const cl_verb *v, const cl_line *l, uint32_t d, int32_t *o) { RUN(v, l, d, o[k] += q); }
static inline void tap_sub(const cl_verb *v, const cl_line *l, uint32_t d, int32_t *o) { RUN(v, l, d, o[k] -= q); }
static inline void tap_mul(const cl_verb *v, const cl_line *l, uint32_t d, int32_t g, int32_t *o) { RUN(v, l, d, o[k] += g * q); }
static inline void store(cl_verb *v, const cl_line *l, const float *x) {      /* does not move idx */
    int16_t *p = v->pool + l->off + l->idx;
    int m = l->len - l->idx, k = 0;
    if (m > N) m = N;
    for (; k < m; k++) *p++ = f16(x[k]);
    for (p = v->pool + l->off; k < N; k++) *p++ = f16(x[k]);
}
static inline void step(cl_line *l) { uint32_t i = l->idx + N; if (i >= l->len) i -= l->len; l->idx = (uint16_t)i; }
static void ap(cl_verb *v, cl_line *l, float *x, float g) {
    float d[N], u[N];
    oldest(v, l, d);
    for (int k = 0; k < N; k++) { u[k] = x[k] - g * d[k]; x[k] = d[k] + g * u[k]; }
    store(v, l, u);
}
static void ap_mod(cl_verb *v, cl_line *l, float *x, float g, float delay) {
    const int32_t n = (int32_t)delay;                     /* between n and n + 1 samples ago */
    const float f = delay - (float)n;
    float a[N], b[N], u[N];
    RUN(v, l, n, a[k] = (float)q);
    RUN(v, l, n + 1, b[k] = (float)q);
    for (int k = 0; k < N; k++) { const float d = a[k] + f * (b[k] - a[k]); u[k] = x[k] - g * d; x[k] = d + g * u[k]; }
    store(v, l, u);
    step(l);
}

static void layout(cl_verb *v) {
    static const float IN[4] = { 142, 107, 379, 277 }, A1[2] = { 672, 908 }, D1[2] = { 4453, 4217 },
                       A2[2] = { 1800, 2656 }, D2[2] = { 3720, 3163 };
    static const float T[2][7] = { { 266, 2974, 1913, 1996, 1990, 187, 1066 }, { 353, 3627, 1228, 2673, 2111, 335, 121 } };
    const float base = CL_FS2 / DAT_FS, k = base * P[v->cur].size;
    uint32_t c = 0;
#define LINE(l, n) do { (l).off = (uint16_t)c; (l).len = (uint16_t)(n); (l).idx = 0; c += (l).len; } while (0)
    if (v->cur == CL_NONLIN) {
        for (int i = 0; i < 4; i++) LINE(v->in[i], IN[i] * base);
        LINE(v->pre, CL_VERB_POOL - c);                     /* pre-delay and gate share one line */
    } else {
        LINE(v->pre, (PRE_MAX + EARLY) * 0.001f * CL_FS2 + 4.0f);
        for (int i = 0; i < 4; i++) LINE(v->in[i], IN[i] * k);
        v->exc = 12.0f * P[v->cur].mod * base;
        for (int s = 0; s < 2; s++) {
            v->nom[s] = A1[s] * k;
            LINE(v->ap1[s], A1[s] * k + v->exc + 3.0f);
            LINE(v->d1[s], D1[s] * k); LINE(v->ap2[s], A2[s] * k); LINE(v->d2[s], D2[s] * k);
            for (int i = 0; i < 7; i++) v->tap[s][i] = (uint16_t)(T[s][i] * k);
        }
    }
#undef LINE
}
void cl_verb_clear(cl_verb *v) {
    memset(v->pool, 0, sizeof v->pool);
    v->lp[0] = v->lp[1] = 0.0f; v->gate = 0.0f;
    v->preNow = 0xFFFF;
    layout(v);
}
void cl_verb_init(cl_verb *v) {
    memset(v, 0, sizeof *v);
    v->seconds = 2.0f; v->toneHz = 5000.0f; v->preMs = 20.0f;
    cl_verb_clear(v);
}

#define MUTE (1.0f / (0.015f * CL_FS2))
static void finish(cl_verb *v, bool go, const int32_t y[2][N], float gain, float *l, float *r, float damp) {
    const float g = gain / (IN_GAIN * 32768.0f);
    float a = v->lp[0], b = v->lp[1], m = v->mute;
    for (int i = 0; i < N; i++) {
        m = go ? cl_min(m + MUTE, 1.0f) : cl_max(m, 0.0f);
        float p = (float)y[0][i], q = (float)y[1][i];
        if (damp > 0.0f) { a = p + damp * (a - p); b = q + damp * (b - q); p = a; q = b; }
        l[i] = m * g * p; r[i] = m * g * q;
    }
    if (damp > 0.0f) { v->lp[0] = a; v->lp[1] = b; }
    v->mute = m;
}

void cl_verb_run(cl_verb *v, const float *in, float *l, float *r) {
    const int n = N;
    if (v->type != v->cur) {
        v->mute -= MUTE * N;
        if (v->mute <= 0.0f) { v->cur = v->type; cl_verb_clear(v); }
    }
    const bool go = v->type == v->cur;
    const prog *p = &P[v->cur];
    const float damp = expf(-6.2831853f * cl_clamp(v->toneHz, 500.0f, 10500.0f) / CL_FS2);
    v->damp += 0.05f * (damp - v->damp);
    const uint16_t pre = (uint16_t)(cl_clamp(v->preMs, 0.0f, PRE_MAX) * 0.001f * CL_FS2 + 1.0f);
    if (v->preNow == 0xFFFF) { v->preNow = pre; v->damp = damp; }
    else if (v->preNow < pre) v->preNow++; else if (v->preNow > pre) v->preNow--;
    const uint32_t D = v->preNow;

    if (v->cur == CL_NONLIN) {
        /* Decay sets the gate: 80..400 ms */
        const float want = cl_clamp(v->seconds * 0.1f, 0.08f, 0.40f) * CL_FS2;
        if (v->gate <= 0.0f) v->gate = want;
        v->gate += cl_clamp(want - v->gate, -4.0f, 4.0f);
        uint32_t t[2][NL];
        for (int s = 0; s < 2; s++) for (int k = 0; k < NL; k++) t[s][k] = D + (uint32_t)(N_T[s][k] * v->gate);
        float x[N];
        for (int i = 0; i < N; i++) x[i] = in[i] * (IN_GAIN * 32768.0f);
        for (int k = 0; k < 4; k++) { ap(v, &v->in[k], x, k < 2 ? p->diff1 : p->diff2); step(&v->in[k]); }
        store(v, &v->pre, x);
        int32_t y[2][N] = { { 0 } };
        for (int s = 0; s < 2; s++)
            for (int k = 0; k < NL; k++)
                if (N_S[s][k] > 0) tap_add(v, &v->pre, t[s][k], y[s]); else tap_sub(v, &v->pre, t[s][k], y[s]);
        step(&v->pre);
        finish(v, go, (const int32_t (*)[N])y, 0.36f, l, r, v->damp);
        return;
    }

    /* two decay multiplies per round of the tank: RT60 -> gain */
    const float want = cl_min(powf(10.0f, -1.5f * p->loop / cl_clamp(v->seconds - p->extra, 0.1f, 20.0f)), 0.985f);
    if (v->decay <= 0.0f) v->decay = want;
    v->decay += 0.05f * (want - v->decay);
    const float decay = v->decay, dd2 = cl_clamp(decay + 0.15f, 0.25f, 0.50f), dmp = v->damp;
    uint32_t e[2][5];
    for (int s = 0; s < 2; s++) for (int k = 0; k < 5; k++) e[s][k] = D + (uint32_t)(E_MS[s][k] * p->size * 0.001f * CL_FS2);
    v->ph += (float)n / CL_FS2;  if (v->ph >= 1.0f) v->ph -= 1.0f;      /* 1 Hz, once per block */
    const float q = v->ph < 0.75f ? v->ph + 0.25f : v->ph - 0.75f;
    const float mod[2] = { v->nom[0] + v->exc * IFX_Sin2Pi01(v->ph), v->nom[1] + v->exc * IFX_Sin2Pi01(q) };

    float x[N], cross[2][N];
    int32_t y[2][N] = { { 0 } };
    for (int i = 0; i < N; i++) x[i] = in[i] * (IN_GAIN * 32768.0f);
    store(v, &v->pre, x);
    if (p->early > 0.0f) {
        const int32_t g = (int32_t)(p->early * 1024.0f);
        int32_t er[2][N] = { { 0 } };
        for (int s = 0; s < 2; s++) {
            for (int k = 0; k < 5; k++) tap_mul(v, &v->pre, e[s][k], (E_G[k] * g) >> 10, er[s]);
            for (int i = 0; i < N; i++) y[s][i] = er[s][i] >> 10;
        }
    }
    RUN(v, &v->pre, D, x[k] = (float)q);
    step(&v->pre);
    for (int k = 0; k < 4; k++) { ap(v, &v->in[k], x, k < 2 ? p->diff1 : p->diff2); step(&v->in[k]); }

    oldest(v, &v->d2[1], cross[0]); oldest(v, &v->d2[0], cross[1]);
    for (int s = 0; s < 2; s++) {
        float a[N], t[N], lp = v->lp[s];
        for (int i = 0; i < N; i++) a[i] = x[i] + decay * cross[s][i];
        ap_mod(v, &v->ap1[s], a, -0.70f, mod[s]);
        oldest(v, &v->d1[s], t);
        store(v, &v->d1[s], a);
        for (int i = 0; i < N; i++) { lp = t[i] + dmp * (lp - t[i]); t[i] = lp * decay; }
        v->lp[s] = lp;
        ap(v, &v->ap2[s], t, dd2);
        store(v, &v->d2[s], t);
    }
    /* output taps, Dattorro table 2: mostly from the other half */
    for (int s = 0; s < 2; s++) {
        const uint16_t *T = v->tap[s];
        const int o = s ^ 1;
        int32_t w[N] = { 0 };
        tap_add(v, &v->d1[o], T[0], w);  tap_add(v, &v->d1[o], T[1], w); tap_sub(v, &v->ap2[o], T[2], w); tap_add(v, &v->d2[o], T[3], w);
        tap_sub(v, &v->d1[s], T[4], w);  tap_sub(v, &v->ap2[s], T[5], w); tap_sub(v, &v->d2[s], T[6], w);
        const int32_t g = (int32_t)(0.6f * 1024.0f * p->late);
        for (int i = 0; i < N; i++) y[s][i] += (w[i] * g) >> 10;
    }
    for (int s = 0; s < 2; s++) { step(&v->d1[s]); step(&v->ap2[s]); step(&v->d2[s]); }
    finish(v, go, (const int32_t (*)[N])y, 1.0f, l, r, 0.0f);
}
