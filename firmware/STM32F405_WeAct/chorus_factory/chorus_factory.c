#include "chorus_factory.h"
#include <math.h>
#include <string.h>

/*
 * Bucket-brigade model after M. Holters and J. Parker, "A Combined Model for a
 * Bucket Brigade Device and its Input and Output Filters", DAFx-18.
 *
 * A BBD samples at its own clock.  Each clock tick, at a time that falls
 * between two audio samples:
 *   - the anti-alias filter's output is evaluated at exactly that instant and
 *     written into the buckets;
 *   - the bucket written stages/2 ticks ago comes out, and the step it causes is
 *     fed into the reconstruction filter's state, again at that instant.
 * Both filters are sums of one-pole terms, so "at that instant" is one table
 * lookup per term.  There is no interpolated delay line: the delay is only the
 * clock, so pitch shift, clock-rate aliasing and loss of treble at slow clocks
 * all come out by themselves.
 */

#define FS            47991.07f
#define TWO_PI        6.28318531f
#define OUT_UNITY     0.505f     /* PCM1808 full scale 3 Vpp, PCM5102 5.94 Vpp: this makes
                                    the pedal unity gain and leaves 6 dB for dry + wet */
#define COMP_REF      0.465f     /* NE570 unity level, 0.775 Vrms (average of the sine) */
#define COMP_FLOOR    0.0046f    /* about 40 dB maximum compressor gain                 */
#define MAX_TICKS     10.0f      /* BBD clock ticks per sample, all lines together: the CPU
                                    budget.  Deep sweeps are made smaller to stay inside it */
#define FADE_STEP     (1.0f / (0.008f * FS))
#define SM_CTRL       0.0165316f /* 1 - exp(-CF_CTRL / (20 ms * FS)): knob smoothing */
#define HISS_FS       1.6e-4f    /* ~0.2 mV of BBD noise against 1.5 V full scale       */

/* fminf/fmaxf are library calls on the Cortex-M4 */
static inline float minf(float a, float b) { return a < b ? a : b; }
static inline float maxf(float a, float b) { return a > b ? a : b; }
static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

/* ---- selection -> tables (main loop) ------------------------------------- */
static void fill(float g[][2 * CF_TERMS], float decay[CF_TERMS], const cf_bbd_filter *f, bool output) {
    const double Ts = 1.0 / (double)FS;
    double s0 = f->r0;
    double rr[2] = { f->r1.re, f->r2.re }, ri[2] = { f->r1.im, f->r2.im };
    const double pr[2] = { f->p1.re, f->p2.re }, pi[2] = { f->p1.im, f->p2.im };

    if (output) {                      /* step response terms: r / p */
        s0 /= f->p0;
        for (int k = 0; k < 2; k++) {
            double d = pr[k] * pr[k] + pi[k] * pi[k];
            double a = (rr[k] * pr[k] + ri[k] * pi[k]) / d, b = (ri[k] * pr[k] - rr[k] * pi[k]) / d;
            rr[k] = a; ri[k] = b;
        }
    } else {                           /* each audio sample is an impulse of area Ts */
        s0 *= Ts;
        for (int k = 0; k < 2; k++) { rr[k] *= Ts; ri[k] *= Ts; }
    }
    for (int i = 0; i <= CF_GRID; i++) {
        float v[CF_TERMS];
        double d = (double)i / CF_GRID, t = (output ? 1.0 - d : d) * Ts;
        v[0] = (float)(s0 * exp((double)f->p0 * t));
        for (int k = 0; k < 2; k++) {
            double e = 2.0 * exp(pr[k] * t), c = cos(pi[k] * t), s = sin(pi[k] * t);
            v[1 + 2 * k] = (float)(e * (rr[k] * c - ri[k] * s));
            v[2 + 2 * k] = (float)(e * (rr[k] * s + ri[k] * c));
        }
        for (int k = 0; k < CF_TERMS; k++) {
            if (i > 0) g[i - 1][2 * k + 1] = v[k] - g[i - 1][2 * k];
            if (i < CF_GRID) g[i][2 * k] = v[k];
        }
    }
    decay[0] = (float)exp((double)f->p0 * Ts);
    for (int k = 0; k < 2; k++) {
        double e = exp(pr[k] * Ts);
        decay[1 + 2 * k] = (float)(e * cos(pi[k] * Ts));
        decay[2 + 2 * k] = (float)(e * sin(pi[k] * Ts));
    }
}

static void build(cf_config *c, uint8_t unit, uint8_t mode) {
    c->u = &CF_UNITS[unit];
    c->m = &c->u->mode[mode];
    fill(c->gin,  c->xDecay, &CF_BBD_FILTERS[c->u->bfIn],  false);
    fill(c->gout, c->yDecay, &CF_BBD_FILTERS[c->u->bfOut], true);
}

void CF_Init(ChorusFactory *cf) {
    memset(cf, 0, sizeof *cf);
    build(&cf->cfg[0], 0, 0);
    cf->rng = 0x1234567u;
    for (int i = 0; i < CF_KNOBS; i++) cf->k[i] = cf->next[i] = cf->knob[i] = cf->cfg[0].m->knob[i];
    cf->lvl = cf->level = OUT_UNITY;
}

void CF_Select(ChorusFactory *cf, uint8_t unit, uint8_t mode) {
    if (unit >= CF_UNIT_COUNT) unit = 0;
    if (mode >= CF_UNITS[unit].modes) mode = 0;
    cf->unit = unit; cf->mode = mode;
}

void CF_Service(ChorusFactory *cf) {
    if (cf->pending || (cf->built[0] == cf->unit && cf->built[1] == cf->mode)) return;
    build(&cf->cfg[cf->active ^ 1u], cf->unit, cf->mode);
    cf->built[0] = cf->unit; cf->built[1] = cf->mode;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    cf->pending = 1;
}

static bool loading(const ChorusFactory *cf) {
    return cf->pending || cf->built[0] != cf->unit || cf->built[1] != cf->mode;
}
void CF_SetKnob(ChorusFactory *cf, int knob, float v) {
    if (knob < 0 || knob >= CF_KNOBS) return;
    cf->next[knob] = clampf(v, 0, 1);
    if (!loading(cf)) cf->knob[knob] = cf->next[knob];
}
void CF_SetLevelDb(ChorusFactory *cf, float dB) { cf->level = OUT_UNITY * powf(10.0f, clampf(dB, -40, 6) * 0.05f); }
void CF_SetHiss(ChorusFactory *cf, float v)     { cf->hiss = clampf(v, 0, 1); }
void CF_SetBypass(ChorusFactory *cf, bool on)   { cf->bypass = on; }
void CF_SetMono(ChorusFactory *cf, bool on)     { cf->mono = on; }

static float rate_hz(const cf_mode *m, float k) {
    if (m->rateHi <= m->rateLo) return m->rateLo * exp2f(4.0f * k - 2.0f);
    if (m->rateLin) return m->rateLo + (m->rateHi - m->rateLo) * k;
    return m->rateLo * powf(m->rateHi / m->rateLo, k);
}
float CF_RateHz(uint8_t unit, uint8_t mode, float knob) { return rate_hz(&CF_UNITS[unit].mode[mode], knob); }

/* ---- audio side ----------------------------------------------------------- */
static void eq_run(uint8_t id, cf_bqs *s, float *x, int n) {
    const cf_eq_def *e = &CF_EQS[id];
    for (int k = 0; k < e->n; k++) {
        const float b0 = e->s[k].b0, b1 = e->s[k].b1, b2 = e->s[k].b2, a1 = e->s[k].a1, a2 = e->s[k].a2;
        float z1 = s[k].z1, z2 = s[k].z2;
        for (int i = 0; i < n; i++) {
            const float in = x[i], y = b0 * in + z1;
            z1 = b1 * in - a1 * y + z2;
            z2 = b2 * in - a2 * y;
            x[i] = y;
        }
        s[k].z1 = z1; s[k].z2 = z2;
    }
}

/* phase in cycles, any value >= 0 -> [-1, 1] */
static inline float lfo(uint8_t shape, float ph) {
    ph -= (float)(int)ph;
    float t = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;      /* triangle, starts at -1 */
    if (shape == CF_TRI) return t;
    float t2 = t * t;                                                /* sin(pi/2 * t) */
    return t * (1.5707963f + t2 * (-0.6459641f + t2 * (0.0796926f - t2 * 0.0046818f)));
}

/* soft clip of the bucket charge: straight for small signals, flat at +-lim */
static inline float bucket_clip(float v, float lim, float k3) {
    if (v >  1.5f * lim) return  lim;
    if (v < -1.5f * lim) return -lim;
    return v - k3 * v * v * v;
}

/* Run one BBD line over n samples.  xs[i] is the input filter's state just after
 * the audio sample before output sample i.  dPer is the tick-period slope. */
static void line_run(const cf_config *c, cf_line *L, const float (*xs)[CF_TERMS], float *out, int n,
                     float dPer, float noise, uint32_t *rng) {
    const uint32_t len = c->u->stages / 2u;
    const float lim = c->u->swing, k3 = 4.0f / (27.0f * lim * lim);
    const float d0 = c->yDecay[0], ar = c->yDecay[1], ai = c->yDecay[2], br = c->yDecay[3], bi = c->yDecay[4];
    float y0 = L->y[0], y1 = L->y[1], y2 = L->y[2], y3 = L->y[3], y4 = L->y[4];
    float t = L->tNext, per = L->period, last = L->last;
    uint32_t pos = L->pos;
    for (int i = 0; i < n; i++) {
        float a = y1 * ar - y2 * ai, b = y1 * ai + y2 * ar;
        y1 = a; y2 = b;
        a = y3 * br - y4 * bi; b = y3 * bi + y4 * br;
        y3 = a; y4 = b;
        y0 *= d0;
        const float *x = xs[i];
        while (t < 1.0f) {
            float g = t * CF_GRID;
            int gi = (int)g;
            float f = g - (float)gi;
            const float *p = c->gin[gi];
            /* real part of state * table; imaginary products enter with a minus */
            float v = x[0] * (p[0] + f * p[1])
                    + x[1] * (p[2] + f * p[3]) - x[2] * (p[4] + f * p[5])
                    + x[3] * (p[6] + f * p[7]) - x[4] * (p[8] + f * p[9]);
            if (noise > 0.0f) {
                *rng = *rng * 1664525u + 1013904223u;
                v += noise * (float)(int32_t)*rng;
            }
            float o = L->bucket[pos];
            L->bucket[pos] = bucket_clip(v, lim, k3);
            if (++pos >= len) pos = 0;
            float dv = o - last;
            last = o;
            p = c->gout[gi];
            y0 += dv * (p[0] + f * p[1]);
            y1 += dv * (p[2] + f * p[3]);
            y2 += dv * (p[4] + f * p[5]);
            y3 += dv * (p[6] + f * p[7]);
            y4 += dv * (p[8] + f * p[9]);
            t += per;
        }
        t -= 1.0f;
        per += dPer;
        out[i] = last + y0 + y1 + y3;
    }
    L->y[0] = y0; L->y[1] = y1; L->y[2] = y2; L->y[3] = y3; L->y[4] = y4;
    L->tNext = t; L->period = per; L->last = last; L->pos = pos;
}

/* clock tick spacing (in samples) for every line, from the LFOs and knobs */
static void periods(const cf_config *c, const cf_state *s, const float *k, float *per) {
    const cf_mode *m = c->m;
    const float toPeriod = 0.001f * FS / (0.5f * (float)c->u->stages);
    const float minPer = (float)c->u->lines / MAX_TICKS, floorMs = minPer / toPeriod;
    const float a = 1.0f / m->dHi, b = 1.0f / m->dLo;       /* 1/ms is proportional to the clock */
    float depth = m->depthPot ? k[CF_DEPTH] : 2.0f * k[CF_DEPTH];
    if (m->law == CF_LAW_CLOCK) depth = minf(depth, minf(1.0f / floorMs - 0.5f * (a + b), 0.45f * (a + b)) / (0.5f * (b - a)));
    else depth = minf(depth, (0.5f * (m->dLo + m->dHi) - floorMs) / (0.5f * (m->dHi - m->dLo)));
    for (int i = 0; i < c->u->lines; i++) {
        int o = i >> 1;
        if (m->slowHz2 <= 0.0f) o = 0;
        float slow = depth * m->slowGain[i] * lfo(m->shape, s->slow[o] + m->phase[i]);
        float fast = m->fastGain[i] != 0.0f ? depth * m->fastGain[i] * m->fastMs * lfo(CF_SINE, s->fast[o] + m->fastPhase[i]) : 0.0f;
        float ms;
        if (m->law == CF_LAW_CLOCK) ms = 1.0f / (0.5f * (a + b) + slow * 0.5f * (b - a));
        else ms = 0.5f * (m->dLo + m->dHi) + slow * 0.5f * (m->dHi - m->dLo);
        per[i] = clampf((ms + fast) * toPeriod, minPer, 4.0f);
    }
}

static void vibe_run(const cf_config *c, cf_state *s, const float *k, const float *in, float *w, int n) {
    static const float C[4] = { 15e-9f, 220e-9f, 470e-12f, 4.7e-9f };
    (void)c;
    /* lamp: heats faster than it cools, so the sweep is lopsided */
    float drive = 0.5f + 0.5f * k[CF_DEPTH] * lfo(CF_SINE, s->slow[0]);
    s->lamp += (drive - s->lamp) * (drive > s->lamp ? 0.017f : 0.008f) * (float)n / CF_CTRL;
    float R = 4700.0f + 250e3f * exp2f(-5.6f * s->lamp);    /* photocell 250k dark .. 5k lit */
    for (int j = 0; j < 4; j++) {
        float t = 1.0f / (2.0f * FS * R * C[j]);
        float target = (t - 1.0f) / (t + 1.0f), a = s->primed ? s->apA[j] : target, da = (target - a) / (float)n;
        float x1 = s->ap[j][0], y1 = s->ap[j][1];
        const float *src = j ? w : in;
        for (int i = 0; i < n; i++) {
            float x = src[i], y = a * (x - y1) + x1;
            x1 = x; y1 = y; w[i] = y; a += da;
        }
        s->ap[j][0] = x1; s->ap[j][1] = y1; s->apA[j] = target;
    }
}

/* one control step (n <= CF_CTRL): d = dry, L/R = effect output */
static void step(ChorusFactory *cf, const cf_config *c, const float *in, float *L, float *R, int n) {
    cf_state *s = &cf->st;
    const cf_unit *u = c->u;
    const cf_mode *m = c->m;
    float d[CF_CTRL], x[CF_CTRL], w[CF_MAX_LINES][CF_CTRL], xs[CF_CTRL][CF_TERMS];

    /* LFOs; everything a rate knob touches scales together */
    if (!s->primed || s->rateKnob != cf->k[CF_RATE]) { s->rateKnob = cf->k[CF_RATE]; s->rateHz = rate_hz(m, s->rateKnob); }
    const float dt = (float)n / FS, hz = s->rateHz, trim = hz / m->rateLo;
    s->slow[0] += dt * hz;                s->slow[1] += dt * m->slowHz2 * trim;
    s->fast[0] += dt * m->fastHz * trim;  s->fast[1] += dt * m->fastHz2 * trim;
    for (int i = 0; i < 2; i++) { s->slow[i] -= (float)(int)s->slow[i]; s->fast[i] -= (float)(int)s->fast[i]; }

    memcpy(d, in, (size_t)n * sizeof(float));
    eq_run(u->eqAll, s->eqAll, d, n);
    const float eff = 2.0f * cf->k[CF_EFFECT];

    if (u->topo == CF_TOPO_VIBE) {
        vibe_run(c, s, cf->k, d, w[0], n);
        s->primed = true;
        for (int i = 0; i < n; i++) {
            L[i] = m->dryL * d[i] + eff * m->wetL[0] * w[0][i];
            R[i] = m->dryR * d[i] + eff * m->wetR[0] * w[0][i];
        }
        return;
    }

    memcpy(x, d, (size_t)n * sizeof(float));
    eq_run(u->eqPre, s->eqPre, x, n);

    float target[CF_MAX_LINES], dPer[CF_MAX_LINES];
    periods(c, s, cf->k, target);
    for (int l = 0; l < u->lines; l++) {
        if (!s->primed) { s->line[l].period = target[l]; s->line[l].env = s->compEnv = COMP_REF; }   /* unity gain: starting at full gain gave a loud burst */
        dPer[l] = (target[l] - s->line[l].period) / (float)n;
    }
    s->primed = true;

    const float noise = cf->hiss * HISS_FS * (1.0f / 2147483648.0f) * 1.732f;
    /* NE570 level detector: 10 k into 0.22 uF = 2.2 ms */
    const float envK = 1.0f / (0.0022f * FS);
    const float fb = minf(m->feedback * eff, 0.9f);
    const int hop = m->feedback > 0.0f ? 1 : n;         /* feedback needs sample steps */
    for (int at = 0; at < n; at += hop) {
        float x0 = s->x[0], x1 = s->x[1], x2 = s->x[2], x3 = s->x[3], x4 = s->x[4];
        for (int i = at; i < at + hop; i++) {
            xs[i][0] = x0; xs[i][1] = x1; xs[i][2] = x2; xs[i][3] = x3; xs[i][4] = x4;
            float v = x[i] + fb * s->fbk;
            if (u->compander) {
                v *= COMP_REF / s->compEnv;
                s->compEnv = maxf(s->compEnv + envK * (fabsf(v) - s->compEnv), COMP_FLOOR);
            }
            const float *k = c->xDecay;
            float a = x1 * k[1] - x2 * k[2] + v, b = x1 * k[2] + x2 * k[1];
            x1 = a; x2 = b;
            a = x3 * k[3] - x4 * k[4] + v; b = x3 * k[4] + x4 * k[3];
            x3 = a; x4 = b;
            x0 = x0 * k[0] + v;
        }
        s->x[0] = x0; s->x[1] = x1; s->x[2] = x2; s->x[3] = x3; s->x[4] = x4;
        for (int l = 0; l < u->lines; l++) {
            cf_line *ln = &s->line[l];
            line_run(c, ln, (const float (*)[CF_TERMS])&xs[at], &w[l][at], hop, dPer[l], noise, &cf->rng);
            if (u->compander)
                for (int i = at; i < at + hop; i++) {
                    float v = w[l][i];
                    ln->env = maxf(ln->env + envK * (fabsf(v) - ln->env), COMP_FLOOR);
                    w[l][i] = v * ln->env * (1.0f / COMP_REF);
                }
        }
        s->fbk = w[0][at + hop - 1];
    }
    for (int l = 0; l < u->lines; l++) s->line[l].period = target[l];     /* no drift */

    if (u->topo == CF_TOPO_DIMENSION) {
        /* out = dry(+bass) + other side's wet - own wet, each through its own
         * coupling high-pass; mode 4 pads the own-side wet by 10 dB */
        float own[2][CF_CTRL];
        for (int l = 0; l < 2; l++) {
            eq_run(m->eqDe, s->eqDe[l], w[l], n);
            memcpy(own[l], w[l], (size_t)n * sizeof(float));
            eq_run(CF_EQ_DIM_OWN, s->own[l], own[l], n);
            eq_run(CF_EQ_DIM_CROSS, s->cross[l], w[l], n);
        }
        eq_run(CF_EQ_DIM_DRY, s->dry, d, n);
        for (int i = 0; i < n; i++) {
            L[i] = d[i] + eff * (w[1][i] - m->ownPad * own[0][i]);
            R[i] = d[i] + eff * (w[0][i] - m->ownPad * own[1][i]);
        }
        return;
    }

    float wl[CF_CTRL] = { 0 }, wr[CF_CTRL] = { 0 };
    for (int l = 0; l < u->lines; l++) {
        const float gl = eff * m->wetL[l], gr = eff * m->wetR[l];
        for (int i = 0; i < n; i++) { wl[i] += gl * w[l][i]; wr[i] += gr * w[l][i]; }
    }
    eq_run(m->eqDe, s->eqDe[0], wl, n);
    eq_run(m->eqDe, s->eqDe[1], wr, n);
    for (int i = 0; i < n; i++) { L[i] = m->dryL * d[i] + wl[i]; R[i] = m->dryR * d[i] + wr[i]; }
}

void CF_Process(ChorusFactory *cf, const float *in, float *left, float *right, int n) {
    while (n > 0) {
        const int b = n < CF_CTRL ? n : CF_CTRL;
        const cf_config *c = &cf->cfg[cf->active];
        float L[CF_CTRL], R[CF_CTRL];

        /* knob smoothing, ~20 ms */
        const float sm = b == CF_CTRL ? SM_CTRL : 1.0f - expf(-(float)b / (0.02f * FS));
        for (int i = 0; i < CF_KNOBS; i++) {
            const float e = cf->knob[i] - cf->k[i];
            cf->k[i] = fabsf(e) < 1e-5f ? cf->knob[i] : cf->k[i] + sm * e;
        }
        const float lvl0 = cf->lvl;
        cf->lvl += sm * (cf->level - cf->lvl);
        const float dl = (cf->lvl - lvl0) / (float)b;
        const float want = cf->mono ? 1.0f : 0.0f;
        cf->monoMix += sm * (want - cf->monoMix);
        if (fabsf(want - cf->monoMix) < 1e-3f) cf->monoMix = want;

        /* the effect fades to the clean signal for bypass and around a model change */
        const float goal = (cf->bypass || cf->pending) ? 0.0f : 1.0f;
        const bool run = goal > 0.0f || cf->fade > 0.0f;
        if (run) step(cf, c, in, L, R, b);

        const float ms = c->m->monoSum, mm = cf->monoMix, trim = c->u->trim;
        float f = cf->fade;
        for (int i = 0; i < b; i++) {
            const float g = (lvl0 + dl * (float)i) * trim, dry = in[i] * OUT_UNITY;
            if (run) {
                f = goal > f ? minf(f + FADE_STEP, goal) : maxf(f - FADE_STEP, goal);
                float mono = ms > 0.0f ? ms * (L[i] + R[i]) : L[i];
                float l = (1.0f - mm) * L[i] + mm * mono, r = (1.0f - mm) * R[i] + mm * mono;
                left[i]  = dry + f * (g * l - dry);
                right[i] = dry + f * (g * r - dry);
            } else {
                left[i] = right[i] = dry;
            }
        }
        cf->fade = f;

        if (cf->pending && f <= 0.0f) {          /* silent: swap tables, start clean */
            memset(&cf->st, 0, sizeof cf->st);
            cf->active ^= 1u;
            for (int i = 0; i < CF_KNOBS; i++) cf->k[i] = cf->knob[i] = cf->next[i];
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            cf->pending = 0;
        } else if (!run) {
            cf->st.primed = false;
        }
        in += b; left += b; right += b; n -= b;
    }
}
