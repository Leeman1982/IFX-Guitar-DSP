#include "uf_util.h"
#include "uf_verb.h"
#include <string.h>
/*
 * Plate, hall, room, shimmer: J. Dattorro's tank, "Effect Design Part 1", JAES 1997 [PUB].
 * NONLIN: diffused taps over a gate.  Spring: dispersive all-pass chains in a loop, after Valimaki,
 * Parker, Abel, "Parametric Spring Reverberation Effect", JAES 2010.
 * Same sound as the Clean Factory's cl_verb for the first four (test.py compares them) at a third of the
 * cost: every line carries N samples of overlap, so that reads never wrap inside a block.
 */
#define DAT_FS   29761.0f
#define IN_GAIN  0.5f                  /* headroom in the int16 lines */
#define FULL     (IN_GAIN * 32768.0f)
#define PRE_MAX  100.0f                /* ms */
#define EARLY    80.0f                 /* ms of early reflections behind the pre-delay */
#define N 8                            /* block */

const char *const UF_VERB_NAME[UF_VERB_COUNT] = { "PLATE", "HALL", "ROOM", "NONLIN", "SPRING", "SHIMMER" };
/* Programs in the style of the early-80s digital reverbs; sizes and levels are estimates [EST]. */
typedef struct { float size, diff1, diff2, early, late, mod, loop, extra, trim; } prog;     /* trim: types matched in loudness */
static const prog P[UF_VERB_COUNT] = {
    /*               size   diffusion     early late  mod   loop, extra: decay time fit, checked in test.py */
    [UF_PLATE]   = { 0.80f, 0.75f, 0.625f, 0.0f, 1.00f, 1.0f, 0.217f, 0.24f, 0.92f },
    [UF_HALL]    = { 1.00f, 0.70f, 0.600f, 0.8f, 0.85f, 1.3f, 0.272f, 0.24f, 1.0f },
    [UF_ROOM]    = { 0.36f, 0.65f, 0.550f, 1.0f, 0.80f, 0.6f, 0.098f, 0.14f, 0.72f },
    [UF_NONLIN]  = { 1.00f, 0.75f, 0.625f, 0.0f, 1.00f, 0.0f, 0.0f, 0.0f, 1.0f },
    [UF_SPRING]  = { .trim = 0.91f },
    [UF_SHIMMER] = { 1.00f, 0.75f, 0.625f, 0.0f, 0.80f, 1.3f, 0.272f, 0.24f, 1.0f },
};
/* early reflections: ms and gain, left / right */
static const float E_MS[2][5] = { { 9.1f, 19.7f, 31.3f, 47.9f, 71.0f }, { 12.7f, 23.9f, 37.1f, 55.3f, 78.1f } };
static const float E_G[5] = { 0.5498f, -0.4502f, 0.3799f, -0.2998f, 0.2197f };
/* NONLIN taps over the gate, 0..1; the signs are written out in gate() */
#define NL 14
static const float N_T[2][NL] = {
    { 0.012f, 0.155f, 0.213f, 0.361f, 0.583f, 0.727f, 0.806f, 0.965f,  0.071f, 0.297f, 0.442f, 0.508f, 0.661f, 0.889f },
    { 0.031f, 0.098f, 0.242f, 0.418f, 0.559f, 0.684f, 0.781f, 0.913f,  0.137f, 0.271f, 0.389f, 0.533f, 0.752f, 0.988f } };

/* ---- lines ------------------------------------------------------------------ */
/* Where the block that began d samples before the current one starts. */
static inline const int16_t *ago(const uf_verb *v, const uf_line *l, int32_t d) {
    int32_t i = (int32_t)l->idx - d; if (i < 0) i += l->len;
    return v->pool + l->off + i;
}
static inline void wrap(uf_verb *v, const uf_line *l) {        /* after writing a block: keep the overlap up to date */
    int16_t *s = v->pool + l->off, *e = s + l->len;
    const int32_t over = (int32_t)l->idx + N - l->len;
    if (over > 0) for (int k = 0; k < over; k++) s[k] = e[k];
    if (l->idx < N) for (int k = l->idx; k < N; k++) e[k] = s[k];
}
static inline void step(uf_line *l) { uint32_t i = l->idx + (uint32_t)N; if (i >= l->len) i -= l->len; l->idx = (uint16_t)i; }
#define S16(x) (fr ? uf_s16r(x) : uf_s16(x))
#define FAST static inline __attribute__((always_inline))
FAST void store(uf_verb *v, const uf_line *l, const float *x, const bool fr) {
    int16_t *p = v->pool + l->off + l->idx;
    for (int k = 0; k < N; k++) p[k] = S16(x[k]);
    wrap(v, l);
}
FAST void ap(uf_verb *v, uf_line *l, float *x, float g, const bool fr) {       /* whole line long; does not step */
    int16_t *p = v->pool + l->off + l->idx;
    for (int k = 0; k < N; k++) { const float d = (float)p[k], u = x[k] - g * d; x[k] = d + g * u; p[k] = S16(u); }
    wrap(v, l);
}
FAST void ap_mod(uf_verb *v, uf_line *l, float *x, float g, float delay, const bool fr) {
    const int32_t n = (int32_t)delay;
    const float f = delay - (float)n;
    const int16_t *a = ago(v, l, n), *b = ago(v, l, n + 1);
    int16_t *p = v->pool + l->off + l->idx;
    for (int k = 0; k < N; k++) {
        const float a0 = (float)a[k], d = fr ? a0 : a0 + f * ((float)b[k] - a0), u = x[k] - g * d;
        x[k] = d + g * u; p[k] = S16(u);
    }
    wrap(v, l); step(l);
}

/* ---- programs ----------------------------------------------------------------- */
static void layout(uf_verb *v) {
    static const float IN[4] = { 142, 107, 379, 277 }, A1[2] = { 672, 908 }, D1[2] = { 4453, 4217 },
                       A2[2] = { 1800, 2656 }, D2[2] = { 3720, 3163 };
    static const float T[2][7] = { { 266, 2974, 1913, 1996, 1990, 187, 1066 }, { 353, 3627, 1228, 2673, 2111, 335, 121 } };
    const float base = CL_FS2 / DAT_FS, k = base * P[v->cur].size;
    uint32_t c = 0;
#define LINE(l, n) do { (l).off = (uint16_t)c; (l).len = (uint16_t)(n); (l).idx = 0; c += (l).len + (uint32_t)N; } while (0)
    if (v->cur == UF_SPRING) return;
    if (v->cur == UF_NONLIN) {
        for (int i = 0; i < 4; i++) LINE(v->in[i], IN[i] * base);
        LINE(v->pre, 22400u);                               /* pre-delay and gate share one line */
        return;
    }
    LINE(v->pre, (PRE_MAX + (P[v->cur].early > 0.0f ? EARLY : 0.0f)) * 0.001f * CL_FS2 + 12.0f);
    for (int i = 0; i < 4; i++) LINE(v->in[i], IN[i] * k);
    v->exc = 12.0f * P[v->cur].mod * base;
    for (int s = 0; s < 2; s++) {
        v->nom[s] = A1[s] * k;
        LINE(v->ap1[s], A1[s] * k + v->exc + 3.0f);
        LINE(v->d1[s], D1[s] * k); LINE(v->ap2[s], A2[s] * k); LINE(v->d2[s], D2[s] * k);
        for (int i = 0; i < 7; i++) v->tap[s][i] = (uint16_t)(T[s][i] * k);
    }
#define UF_SHIM 0.30f                                       /* octave's share of each round [EST] */
#define GRAIN 1536                                          /* 64 ms */
    if (v->cur == UF_SHIMMER) LINE(v->grain, GRAIN + 2 * N);
#undef LINE
}
static void begin(uf_verb *v) {                             /* the pool is cleared bit by bit in uf_verb_run */
    v->cur = v->type < UF_VERB_COUNT ? v->type : 0;
    v->open = v->lp[0] = v->lp[1] = v->gate = v->decay = v->hp[0] = v->hp[1] = 0.0f;
    memset(v->q, 0, sizeof v->q);
    v->third = 0; v->heads = 0; v->preNow = 0xFFFF; v->restart = false;
    v->mod[0] = v->mod[1] = 0.0f;
    v->wipe = UF_VERB_POOL / 2;
    layout(v);
}
void uf_verb_init(uf_verb *v) {
    uf_zero(v, sizeof *v);
    v->seconds = 2.0f; v->toneHz = 5000.0f; v->preMs = 20.0f;
    begin(v); v->wipe = 0;
}

FAST void finish(const float *y, float *o, float g, float m0, float m1) {
    float m = m0 * g; const float d = (m1 - m0) * g * (1.0f / N);
    for (int i = 0; i < N; i++) { m += d; o[i] = m * y[i]; }
}

/* ---- tank ------------------------------------------------------------------------ *
 * fr: frozen solid.  Then the loop has no loss at all: gain 1, no damping, whole-sample delays, results
 * rounded instead of truncated.  Only rounding noise, 70 dB down after a minute, is added. */
FAST void tank(uf_verb *v, const float *in, float y[2][N], uint32_t D, const bool fr) {
    const prog *p = &P[v->cur];
    /* two decay multiplies per round of the tank: RT60 -> gain */
    if (v->secDone != v->seconds || v->decay <= 0.0f) {
        v->secDone = v->seconds;
        v->goal = cl_min(expf(-2.3025851f * 1.5f * p->loop / cl_clamp(v->secDone - p->extra, 0.1f, 20.0f)), 0.985f);
        if (v->decay <= 0.0f) v->decay = v->goal;
    }
    v->decay += 0.05f * (v->goal - v->decay);
    const float decay = fr ? 1.0f : uf_lerp(v->decay, 1.0f, v->fz);
    const float dd2 = cl_clamp(v->decay + 0.15f, 0.25f, 0.50f), dmp = v->damp * (1.0f - v->fz);
    float mod[2];
    if (v->freeze) {                                        /* come to rest on a whole sample */
        for (int s = 0; s < 2; s++) {
            const float t = (float)(int32_t)(v->mod[s] + 0.5f);
            v->mod[s] = uf_ramp(v->mod[s], t, 0.02f);
            mod[s] = v->mod[s];
        }
    } else {
        v->ph = uf_wrap(v->ph + (float)N / CL_FS2);         /* 1 Hz, once per block */
        const float a = v->nom[0] + v->exc * uf_sin(v->ph), b = v->nom[1] + v->exc * uf_sin(uf_wrap(v->ph + 0.25f));
        mod[0] = v->mod[0] = v->mod[0] > 0.0f ? uf_ramp(v->mod[0], a, 0.1f) : a;
        mod[1] = v->mod[1] = v->mod[1] > 0.0f ? uf_ramp(v->mod[1], b, 0.1f) : b;
    }

    float x[N], cross[2][N];
    const float open = (1.0f - v->fz) * FULL;                /* frozen: what is played now stays dry */
    for (int i = 0; i < N; i++) x[i] = in[i] * open;
    store(v, &v->pre, x, false);
    if (p->early > 0.0f) for (int s = 0; s < 2; s++) {
        const int16_t *t[5];
        for (int k = 0; k < 5; k++) t[k] = ago(v, &v->pre, (int32_t)(D + (uint32_t)(E_MS[s][k] * p->size * 0.001f * CL_FS2)));
        const int32_t g0 = (int32_t)(p->early * E_G[0] * 4096.0f), g1 = (int32_t)(p->early * E_G[1] * 4096.0f), g2 = (int32_t)(p->early * E_G[2] * 4096.0f),
                      g3 = (int32_t)(p->early * E_G[3] * 4096.0f), g4 = (int32_t)(p->early * E_G[4] * 4096.0f);
        for (int i = 0; i < N; i++) y[s][i] = (float)(g0 * t[0][i] + g1 * t[1][i] + g2 * t[2][i] + g3 * t[3][i] + g4 * t[4][i]) * (1.0f / 4096.0f);
    } else for (int i = 0; i < N; i++) y[0][i] = y[1][i] = 0.0f;
    { const int16_t *t = ago(v, &v->pre, (int32_t)D); for (int i = 0; i < N; i++) x[i] = (float)t[i]; }
    step(&v->pre);
    for (int k = 0; k < 4; k++) { ap(v, &v->in[k], x, k < 2 ? p->diff1 : p->diff2, false); step(&v->in[k]); }

    if (v->cur == UF_SHIMMER) {                             /* last block's tail, an octave up, goes round again */
        const int16_t *h = v->pool + v->grain.off;
        /* the tank multiplies power by about 1 / (1 - decay^4): taken out here, or long decays would run away */
        const float d2 = v->decay * v->decay, amt = fr ? 0.0f : UF_SHIM * sqrtf(1.0f - d2 * d2);
        for (int k = 0; k < 2; k++) {                       /* two heads at twice the speed, half a grain apart */
            int32_t d = GRAIN - ((v->heads + k * (GRAIN / 2)) % GRAIN);      /* samples ago, shrinking by one a sample */
            for (int i = 0; i < N; i++) {
                if (d <= 0) d += GRAIN;
                int32_t n = (int32_t)v->grain.idx + i - d - N; if (n < 0) n += v->grain.len; if (n < 0) n += v->grain.len;
                const float u = (float)d * (1.0f / GRAIN), w = 4.0f * u * (1.0f - u);      /* w w (..) is sin^2 within 0.003 */
                x[i] += amt * w * w * (0.556f + 0.444f * w) * (float)h[n];
                d--;
            }
        }
        v->heads = (v->heads + N) % GRAIN;
    }
    if (fr) for (int i = 0; i < N; i++) x[i] = 0.0f;
    else if (v->fz > 0.0f) for (int i = 0; i < N; i++) x[i] *= 1.0f - v->fz;

    for (int s = 0; s < 2; s++) {
        const uf_line *o = &v->d2[s ^ 1]; const int16_t *q = v->pool + o->off + o->idx;      /* oldest */
        for (int i = 0; i < N; i++) cross[s][i] = x[i] + decay * (float)q[i];
    }
    for (int s = 0; s < 2; s++) {
        float *a = cross[s], t[N], lp = v->lp[s];
        ap_mod(v, &v->ap1[s], a, -0.70f, mod[s], fr);
        int16_t *q = v->pool + v->d1[s].off + v->d1[s].idx;
        for (int i = 0; i < N; i++) {
            const float u = (float)q[i];
            if (fr) t[i] = u; else { lp = u + dmp * (lp - u); t[i] = lp * decay; }
            q[i] = S16(a[i]);
        }
        wrap(v, &v->d1[s]);
        if (fr) lp = t[N - 1];
        v->lp[s] = lp;
        ap(v, &v->ap2[s], t, dd2, fr);
        store(v, &v->d2[s], t, fr);
    }
    /* output taps, Dattorro table 2: mostly from the other half */
    const float g = 0.6f * p->late;
    for (int s = 0; s < 2; s++) {
        const uint16_t *T = v->tap[s];
        const int o = s ^ 1;
        const int16_t *a = ago(v, &v->d1[o], T[0]), *b = ago(v, &v->d1[o], T[1]), *c = ago(v, &v->ap2[o], T[2]), *d = ago(v, &v->d2[o], T[3]),
                      *e = ago(v, &v->d1[s], T[4]), *f = ago(v, &v->ap2[s], T[5]), *h = ago(v, &v->d2[s], T[6]);
        for (int i = 0; i < N; i++) y[s][i] += g * (float)((int32_t)a[i] + b[i] - c[i] + d[i] - e[i] - f[i] - h[i]);
    }
    for (int s = 0; s < 2; s++) { step(&v->d1[s]); step(&v->ap2[s]); step(&v->d2[s]); }

    if (v->cur == UF_SHIMMER) {                             /* for the next block: treble above 5 kHz would fold over */
        float z0 = v->q[0][0], z1 = v->q[0][1], z2 = v->q[0][2], w[N];      /* and below 150 Hz an octave up is still mud */
        for (int i = 0; i < N; i++) { z0 += 0.62f * (0.5f * (y[0][i] + y[1][i]) - z0); z1 += 0.62f * (z0 - z1); z2 += 0.04f * (z1 - z2); w[i] = z1 - z2; }
        v->q[0][0] = z0; v->q[0][1] = z1; v->q[0][2] = z2;
        store(v, &v->grain, w, false); step(&v->grain);
    }
}
static __attribute__((noinline)) void tank_run(uf_verb *v, const float *in, float y[2][N], uint32_t D) { tank(v, in, y, D, false); }
static __attribute__((noinline)) void tank_held(uf_verb *v, const float *in, float y[2][N], uint32_t D) { tank(v, in, y, D, true); }

/* ---- non-linear ------------------------------------------------------------------- */
static void gate(uf_verb *v, const float *in, float y[2][N], uint32_t D) {
    const prog *p = &P[UF_NONLIN];
    const float want = cl_clamp(v->seconds * 0.1f, 0.08f, 0.40f) * CL_FS2;      /* Decay sets the gate: 80..400 ms */
    if (v->gate <= 0.0f) v->gate = want;
    v->gate += cl_clamp(want - v->gate, -4.0f, 4.0f);
    float x[N];
    for (int i = 0; i < N; i++) x[i] = in[i] * FULL;
    for (int k = 0; k < 4; k++) { ap(v, &v->in[k], x, k < 2 ? p->diff1 : p->diff2, false); step(&v->in[k]); }
    if (v->fz > 0.0f) {                                     /* freeze: the line, 0.93 s, goes round and round untouched */
        const int16_t *q = v->pool + v->pre.off + v->pre.idx;
        for (int i = 0; i < N; i++) x[i] = v->fz >= 1.0f ? (float)q[i] : uf_lerp(x[i], (float)q[i], v->fz);
    }
    store(v, &v->pre, x, false);
    for (int s = 0; s < 2; s++) {
        const int16_t *t[NL];
        for (int k = 0; k < NL; k++) t[k] = ago(v, &v->pre, (int32_t)(D + (uint32_t)(N_T[s][k] * v->gate)));
        int32_t a[N];
        for (int i = 0; i < N; i++) a[i] = t[0][i] + t[1][i] + t[2][i] + t[3][i] + t[4][i] + t[5][i] + t[6][i] + t[7][i];
        for (int i = 0; i < N; i++) y[s][i] = (float)(a[i] - t[8][i] - t[9][i] - t[10][i] - t[11][i] - t[12][i] - t[13][i]);
    }
    step(&v->pre);
    float a = v->lp[0], b = v->lp[1]; const float d = v->damp;
    for (int i = 0; i < N; i++) { a = y[0][i] + d * (a - y[0][i]); b = y[1][i] + d * (b - y[1][i]); y[0][i] = 0.36f * a; y[1][i] = 0.36f * b; }
    v->lp[0] = a; v->lp[1] = b;
}

/* ---- springs ------------------------------------------------------------------------ *
 * Two springs as in a Fender amplifier's tank: first arrivals 33 and 41 ms [PUB: Accutronics type 4], echoes at
 * twice that.  High notes travel slower, up to a limit near 4 kHz: a chain of first-order all-passes at
 * 8 kHz makes that chirp.  Number of sections and coefficient [EST], of the size the paper gives. */
#define SP_FS (CL_FS / 6.0f)
#define SP_A  0.62f
static const float SP_MS[2] = { 33.0f, 41.0f };
static const float SP_LP[2][5] = {     /* 4th-order elliptic, 3.35 kHz at fs/2: both ways between 24 and 8 kHz */
    { 0.030913206f, 0.03534311f, 0.030913206f, -1.190167f, 0.44348329f },
    { 1.0f, -0.31502704f, 1.0f, -1.1230276f, 0.80766386f }
};
static inline void lp4(float z[4], const float *x, float *y) {
    for (int i = 0; i < N; i++) y[i] = x[i];
    for (int k = 0; k < 2; k++) {
        const float *c = SP_LP[k];
        const float b0 = c[0], b1 = c[1], b2 = c[2], a1 = c[3], a2 = c[4];
        float z1 = z[2 * k], z2 = z[2 * k + 1];
        for (int i = 0; i < N; i++) { const float u = y[i], o = b0 * u + z1; z1 = b1 * u - a1 * o + z2; z2 = b2 * u - a2 * o; y[i] = o; }
        z[2 * k] = z1; z[2 * k + 1] = z2;
    }
}
/* s holds the previous value of every node: y = s[k] + a (x - s[k + 1]), one multiply per section */
static float chain(float *s, float x, float a) {
    float z = s[0];
    for (float *const e = s + UF_SPRING_AP; s != e; s += 4) {
        const float z1 = s[1], z2 = s[2], z3 = s[3], z4 = s[4];
        s[0] = x; x = z + a * (x - z1);
        s[1] = x; x = z1 + a * (x - z2);
        s[2] = x; x = z2 + a * (x - z3);
        s[3] = x; x = z3 + a * (x - z4);
        z = z4;
    }
    *s = x;
    return x;
}
static void spring_tick(uf_verb *v, int s, float in, float g, float dmp, float a) {
    uf_spring *q = &v->sp.s[s];
    /* the chain itself holds back the lows by 80 (1 - a) / (1 + a) samples */
    const uint32_t one = (uint32_t)(SP_MS[s] * 0.001f * SP_FS), own = (uint32_t)(UF_SPRING_AP * (1.0f - SP_A) / (1.0f + SP_A)), L = 2u * one - own;
    uint32_t w = q->w;
    uint32_t at = w + UF_SPRING_LEN - one; if (at >= UF_SPRING_LEN) at -= UF_SPRING_LEN;    /* halfway: half a round trip to the first arrival */
    q->line[at] += in;
    uint32_t r = w + UF_SPRING_LEN - L; if (r >= UF_SPRING_LEN) r -= UF_SPRING_LEN;
    q->lp = q->line[r] + dmp * (q->lp - q->line[r]);
    const float o = chain(q->ap, q->lp, a);
    q->line[w] = -g * o;
    q->w = w + 1 < UF_SPRING_LEN ? w + 1 : 0;
    q->out = o;
}
static void springs(uf_verb *v, const float *in, float y[2][N], uint32_t D) {
    if (v->secDone != v->seconds || v->decay <= 0.0f) {
        v->secDone = v->seconds;
        v->goal = cl_min(expf(-6.9077553f * 0.074f / cl_clamp(v->secDone, 0.2f, 10.0f)), 0.97f);
        if (v->decay <= 0.0f) v->decay = v->goal;
    }
    v->decay += 0.05f * (v->goal - v->decay);
    const float g = v->fz >= 1.0f ? 1.0f : uf_lerp(v->decay, 1.0f, v->fz), fi = 1.0f - v->fz;
    const float dmp = v->damp * v->damp * v->damp * fi;                 /* same corner at a third of the rate */
    /* the springs never rest: a slow wander of the chirp blurs later echoes */
    if (!v->freeze) v->ph = uf_wrap(v->ph + 0.37f * (float)N / CL_FS2);
    const float a0 = SP_A + 0.006f * uf_sin(v->ph), a1 = SP_A + 0.01f - 0.006f * uf_sin(uf_wrap(v->ph * 2.0f));

    float x[N];
    int16_t *pre = v->sp.pre;
    for (int i = 0; i < N; i++) {                                       /* 16-bit pre-delay, 4096 long */
        pre[(v->heads + i) & 4095] = uf_s16(in[i] * fi * FULL);
        x[i] = (float)pre[(v->heads + i - (int32_t)D) & 4095];
    }
    v->heads = (v->heads + N) & 4095;
    lp4(v->q[0], x, x);
    float u[2][N];
    for (int i = 0; i < N; i++) {
        u[0][i] = u[1][i] = 0.0f;
        if (++v->third >= 3) {
            v->third = 0;
            spring_tick(v, 0, fi * x[i], g, dmp, a0); spring_tick(v, 1, fi * x[i], g, dmp, a1);
            const float p = v->sp.s[0].out, q = v->sp.s[1].out;
            u[0][i] = 3.0f * (p + 0.35f * q); u[1][i] = 3.0f * (q + 0.35f * p);
        }
    }
    for (int s = 0; s < 2; s++) {
        lp4(v->q[1 + s], u[s], y[s]);
        float h = v->hp[s];                                          /* the transducers pass little below 100 Hz [EST] */
        for (int i = 0; i < N; i++) { const float o = y[s][i]; h += 0.026f * (o - h); y[s][i] = 0.9f * (o - h); }
        v->hp[s] = h;
    }
}

#define MUTE (1.0f / (0.015f * CL_FS2))
void uf_verb_run(uf_verb *v, const float *in, float *l, float *r) {
    const bool held = v->freeze && v->fz > 0.0f, change = (v->type != v->cur || v->restart) && !held;
    if (v->wipe) {                                          /* 1 KB per call: 8 ms of silence */
        const uint32_t n = v->wipe < 512u ? v->wipe : 512u;
        v->wipe -= n; uf_zero(v->words + v->wipe, 4u * n);
        for (int i = 0; i < N; i++) l[i] = r[i] = 0.0f;
        return;
    }
    const float m0 = v->mute;
    v->mute = uf_ramp(m0, change ? 0.0f : 1.0f, MUTE * N);
    if (change && m0 <= 0.0f) { begin(v); for (int i = 0; i < N; i++) l[i] = r[i] = 0.0f; return; }

    const float tone = v->toneHz;
    if (v->toneDone != tone) { v->toneDone = tone; v->dampGoal = expf(-6.2831853f * cl_clamp(tone, 500.0f, 10500.0f) / CL_FS2); }
    const float damp = v->dampGoal;
    v->damp += 0.05f * (damp - v->damp);
    const uint16_t pre = (uint16_t)(cl_clamp(v->preMs, 0.0f, PRE_MAX) * 0.001f * CL_FS2 + 1.0f);
    if (v->preNow == 0xFFFF) { v->preNow = pre; v->damp = damp; }
    else if (v->preNow < pre) v->preNow++; else if (v->preNow > pre) v->preNow--;
    const uint32_t D = v->preNow;
    v->fz = uf_ramp(v->fz, v->freeze ? 1.0f : 0.0f, N / (0.02f * CL_FS2));

    float y[2][N], x[N];
    if (v->open < 1.0f) {                                   /* start the empty lines without a step */
        for (int i = 0; i < N; i++) { v->open = cl_min(v->open + 1.0f / 256.0f, 1.0f); x[i] = v->open * in[i]; }
        in = x;
    }
    if (v->cur == UF_NONLIN) gate(v, in, y, D);
    else if (v->cur == UF_SPRING) springs(v, in, y, D);
    else if (v->fz >= 1.0f && v->mod[0] == (float)(int32_t)v->mod[0] && v->mod[1] == (float)(int32_t)v->mod[1]) tank_held(v, in, y, D);
    else tank_run(v, in, y, D);
    finish(y[0], l, P[v->cur].trim / FULL, m0, v->mute);
    finish(y[1], r, P[v->cur].trim / FULL, m0, v->mute);
}
