#include "uf_util.h"
#include "uf_mod.h"
#include "chorus_factory.h"            /* circuit tables of the bucket-brigade units */
#include <string.h>
/*
 * [SCH] schematic   [PUB] published figure or measurement   [EST] no source: an estimate
 *
 * Units 0..4 take every filter, delay, rate and mix figure from the Chorus Factory's tables
 * (../chorus_factory/cf_models.c, cf_tables.c, sources in its README).  There each clock tick of
 * the BBD is computed.  Here its clock, 42 kHz and up, is taken as fast enough to call the chip a
 * moving delay between the same two analogue filters: a third of the cost, and the difference
 * (faint clock images) is measured in tools/ninja_warrior/test.py.
 */
#define B 16                           /* control step */
#define R_FS (1.0f / CL_FS)
#define PI_  3.14159265f

const char *const UF_MOD_NAME[UF_MOD_COUNT] = { "CE-1", "CE-2", "DIM-D", "TRISTEREO", "TC SCF", "UNI-VIBE", "FLANGER",
                                                "PHASE 90", "SMALLSTONE", "OPTO TREM", "HARM TREM", "ROTARY" };
typedef struct { uint8_t cf, mode; float lo, hi; uint8_t rate, depth, mix; float trim; } unit;
/* rates: Hz at knob 0 and 10, logarithmic (the cf units bring their own).  trim: loudness match, test.py */
static const unit U[UF_MOD_COUNT] = {
    [UF_CE1]        = { CF_CE1, 0, 0, 0,             48, 100, 100, 1.00f },
    [UF_CE2]        = { CF_CE2, 0, 0, 0,             32, 120, 100, 0.82f },
    [UF_DIMD]       = { CF_DIMD, 2, 0, 0,           100, 100, 100, 0.68f },
    [UF_TRISTEREO]  = { CF_TRISTEREO, 0, 0, 0,      100, 100, 100, 0.95f },
    [UF_SCF]        = { CF_SCF, 0, 0, 0,             72,  60, 100, 0.80f },
    [UF_UNIVIBE]    = { 0, 0, 0.8f, 7.6f,            68, 160, 100, 1.00f },     /* top speed 7.6 Hz [PUB] */
    [UF_FLANGER]    = { 0, 0, 0.0625f, 10.0f,        48, 160, 100, 0.72f },     /* 16 s .. 100 ms [PUB: Boss BF-2B, HF-2] */
    [UF_PHASE90]    = { 0, 0, 0.1f, 6.0f,            72, 200, 100, 0.72f },     /* [EST] */
    [UF_SMALLSTONE] = { 0, 0, 0.05f, 5.0f,           60, 200, 100, 0.60f },     /* [EST] */
    [UF_OPTO]       = { 0, 0, 3.0f, 10.0f,           84, 120, 200, 1.50f },     /* slowest about 3.8 Hz on one amp [PUB] */
    [UF_HARMONIC]   = { 0, 0, 2.0f, 9.0f,            80, 160, 200, 1.35f },     /* [EST] */
    [UF_ROTARY]     = { 0, 0, 0.8f, 6.7f,            40, 160, 200, 1.52f },     /* horn 48 and 400 rpm [PUB] */
};
static const cf_mode *cfm(int t) { return &CF_UNITS[U[t].cf].mode[U[t].mode]; }
float uf_mod_hz(int t, float k) {
    if (t <= UF_SCF) return CF_RateHz(U[t].cf, U[t].mode, k);
    return U[t].lo * expf(k * logf(U[t].hi / U[t].lo));
}
void uf_mod_stock(int t, uint16_t k[3]) { k[0] = U[t].rate; k[1] = U[t].depth; k[2] = U[t].mix; }

/* ---- bucket-brigade filters: partial fractions, sampled --------------------- */
static void bbd_design(uf_bbdf *f, const cf_bbd_filter *d) {
    f->b[0] = d->r0 * R_FS; f->a[0] = expf(d->p0 * R_FS);
    const cf_cplx r[2] = { d->r1, d->r2 }, p[2] = { d->p1, d->p2 };
    float want = -d->r0 / d->p0, got = f->b[0] / (1.0f - f->a[0]);       /* gain at 0 Hz */
    for (int k = 0; k < 2; k++) {
        const float e = expf(p[k].re * R_FS), c = e * cosf(p[k].im * R_FS), s = e * sinf(p[k].im * R_FS);
        f->b[1 + 2 * k] = 2.0f * R_FS * r[k].re; f->b[2 + 2 * k] = -2.0f * R_FS * (r[k].re * c + r[k].im * s);
        f->a[1 + 2 * k] = 2.0f * c;              f->a[2 + 2 * k] = -e * e;
        const float q = p[k].re * p[k].re + p[k].im * p[k].im;
        if (q > 0.0f) want -= 2.0f * (r[k].re * p[k].re + r[k].im * p[k].im) / q;
        got += (f->b[1 + 2 * k] + f->b[2 + 2 * k]) / (1.0f - f->a[1 + 2 * k] - f->a[2 + 2 * k]);
    }
    for (int i = 0; i < 5; i++) f->b[i] *= want / got;  /* sampling a response with a steep start loses some of it */
}
static void bbd_run(uf_bbdf *f, float *x) {
    const float b0 = f->b[0], a0 = f->a[0], b1 = f->b[1], b2 = f->b[2], a1 = f->a[1], a2 = f->a[2], b3 = f->b[3], b4 = f->b[4], a3 = f->a[3], a4 = f->a[4];
    float z0 = f->z[0], z1 = f->z[1], z2 = f->z[2], z3 = f->z[3], z4 = f->z[4];
    if (b3 == 0.0f && b4 == 0.0f)                       /* CE-1, CE-2: third-order circuits */
        for (int i = 0; i < B; i++) {
            const float v = x[i], p = b1 * v + z1;
            z0 = a0 * z0 + b0 * v;
            z1 = b2 * v + a1 * p + z2; z2 = a2 * p;
            x[i] = z0 + p;
        }
    else
        for (int i = 0; i < B; i++) {
            const float v = x[i], p = b1 * v + z1, q = b3 * v + z3;
            z0 = a0 * z0 + b0 * v;
            z1 = b2 * v + a1 * p + z2; z2 = a2 * p;
            z3 = b4 * v + a3 * q + z4; z4 = a4 * q;
            x[i] = z0 + p + q;
        }
    f->z[0] = z0; f->z[1] = z1; f->z[2] = z2; f->z[3] = z3; f->z[4] = z4;
}
/* Two samples per turn: without moving "new" to "old", and half the loop overhead. */
static uf_bq *eq(uint8_t id, uf_bq *s, float *x) {      /* returns the next free state */
    const cf_eq_def *e = &CF_EQS[id];
    for (int k = 0; k < e->n; k++, s++) {
        const float b0 = e->s[k].b0, b1 = e->s[k].b1, b2 = e->s[k].b2, a1 = e->s[k].a1, a2 = e->s[k].a2;
        float z1 = s->z1, z2 = s->z2;
        if (b2 == 0.0f && a2 == 0.0f)
            for (float *p = x, *const end = x + B; p != end; p += 2) {
                const float u = p[0], v = p[1], y = b0 * u + z1, w = b0 * v + (b1 * u - a1 * y);
                z1 = b1 * v - a1 * w; p[0] = y; p[1] = w;
            }
        else
            for (float *p = x, *const end = x + B; p != end; p += 2) {
                const float u = p[0], v = p[1], y = b0 * u + z1, w = b0 * v + (b1 * u - a1 * y + z2);
                z1 = b1 * v - a1 * w + (b2 * u - a2 * y); z2 = b2 * v - a2 * w; p[0] = y; p[1] = w;
            }
        s->z1 = z1; s->z2 = z2;
    }
    return s;
}

/* ---- delay ring -------------------------------------------------------------- */
static void put(uf_mod *m, const float *x) {            /* w is a multiple of B */
    float *p = m->ring + 1 + m->w;
    for (int i = 0; i < B; i++) p[i] = x[i];
    m->w = (m->w + B) & (UF_RING - 1u);
    if (m->w == B) { m->ring[UF_RING + 1] = m->ring[1]; m->ring[UF_RING + 2] = m->ring[2]; m->ring[UF_RING + 3] = m->ring[3]; }
    if (m->w == 0) m->ring[0] = m->ring[UF_RING];
}
/* delay gliding from d0 to d1 samples, for the block of which the first sample sits at w;
 * cubic: linear interpolation would make the treble flutter with the sweep */
static void rd(const uf_mod *m, uint32_t w, float d0, float d1, float *out) {
    const float dd = 1.0f - (d1 - d0) * (1.0f / B);
    float p = (float)w + (float)UF_RING - d0;
    for (int i = 0; i < B; i++, p += dd) {
        const int32_t n = (int32_t)p;
        const float f = p - (float)n, *s = m->ring + ((uint32_t)n & (UF_RING - 1u));      /* s[1] is sample n */
        const float a = s[0], b = s[1], c = s[2], d = s[3];
        const float c1 = 0.5f * (c - a), c3 = 0.5f * (d - a) + 1.5f * (b - c), c2 = c - b - c1 - c3;
        out[i] = b + f * (c1 + f * (c2 + f * c3));
    }
}

/* ---- units 0..4 ---------------------------------------------------------------- */
#define COMP_REF   0.465f              /* NE570 compander, as in chorus_factory.c */
#define COMP_FLOOR 0.0046f
#define ENV_K      (1.0f / (0.0022f * CL_FS))
static float shape(uint8_t s, float ph) { ph = uf_wrap(ph); return s == CF_TRI ? uf_tri(ph) : uf_sin(ph < 0.25f ? ph + 0.75f : ph - 0.25f); }

static void chorus(uf_mod *m, const float *in, float *L, float *R) {
    const cf_unit *u = &CF_UNITS[U[m->cur].cf];
    const cf_mode *c = cfm(m->cur);
    const float trim = m->hz / c->rateLo, eff = 2.0f * m->k[2];
    m->ph = uf_wrap(m->ph + B * R_FS * m->hz);
    m->ph2 = uf_wrap(m->ph2 + B * R_FS * c->fastHz * trim);

    float d[B], x[B], w[3][B];
    for (int i = 0; i < B; i++) d[i] = in[i];
    uf_bq *s = eq(u->eqAll, m->eq, d);
    for (int i = 0; i < B; i++) x[i] = d[i];
    s = eq(u->eqPre, s, x);
    if (u->compander) {
        float env = m->env;
        for (int i = 0; i < B; i++) {
            const float v = x[i] * (COMP_REF / env);
            env += ENV_K * (fabsf(v) - env); if (env < COMP_FLOOR) env = COMP_FLOOR;
            x[i] = v;
        }
        m->env = env;
    }
    bbd_run(&m->in, x);
    const float lim = u->swing, k3 = 4.0f / (27.0f * lim * lim);      /* the buckets overload softly */
    for (int i = 0; i < B; i++) {
        const float v = x[i];
        x[i] = v > 1.5f * lim ? lim : v < -1.5f * lim ? -lim : v - k3 * v * v * v;
    }
    const uint32_t at = m->w;
    put(m, x);

    /* the delay in force is the clock's average over the time spent in the chip: half a delay ago */
    const float mid = 0.5f * (c->dLo + c->dHi), half = 0.5f * (c->dHi - c->dLo), lag = 1.0f - 0.0005f * mid * m->hz;
    const float a = 1.0f / c->dHi, b = 1.0f / c->dLo;
    float depth = c->depthPot ? m->k[1] : 2.0f * m->k[1];
    if (c->law == CF_LAW_CLOCK) depth = cl_min(depth, 0.9f * (a + b) / (b - a));
    else depth = cl_min(depth, (mid - 0.5f) / half);
    for (int l = 0; l < u->lines; l++) {
        const float sl = depth * c->slowGain[l] * shape(c->shape, m->ph + c->phase[l] + lag);
        float ms = c->law == CF_LAW_CLOCK ? 1.0f / (0.5f * (a + b) + sl * 0.5f * (b - a)) : mid + sl * half;
        if (c->fastGain[l] != 0.0f) ms += depth * c->fastGain[l] * c->fastMs * shape(CF_SINE, m->ph2 + c->fastPhase[l]);
        const float n = cl_clamp(ms * (1.0f + 1.0f / (float)u->stages) * 0.001f * CL_FS, 4.0f, (float)(UF_RING - 2 * B));
        if (!m->primed) m->d[l] = n;
        rd(m, at, m->d[l], n, w[l]);
        m->d[l] = n;
    }
    m->primed = true;
    if (u->lines == 3)                                                  /* two output filters do for three lines */
        for (int i = 0; i < B; i++) {
            const float p = w[0][i], q = w[1][i], r = w[2][i];
            w[0][i] = c->wetL[0] * p + c->wetL[1] * q + c->wetL[2] * r;
            w[1][i] = c->wetR[0] * p + c->wetR[1] * q + c->wetR[2] * r;
        }
    const int buses = u->lines > 1 ? 2 : 1;
    for (int l = 0; l < buses; l++) {
        bbd_run(&m->out[l], w[l]);
        if (u->compander) {
            float env = m->envw[l];
            for (int i = 0; i < B; i++) {
                const float v = w[l][i];
                env += ENV_K * (fabsf(v) - env); if (env < COMP_FLOOR) env = COMP_FLOOR;
                w[l][i] = v * env * (1.0f / COMP_REF);
            }
            m->envw[l] = env;
        }
        s = eq(c->eqDe, s, w[l]);
    }
    if (u->topo == CF_TOPO_DIMENSION) {
        /* dry with a bass lift, plus the other side's wet, minus the own side's, each through its own coupling [SCH] */
        float own[2][B];
        for (int l = 0; l < 2; l++) {
            for (int i = 0; i < B; i++) own[l][i] = w[l][i];
            s = eq(CF_EQ_DIM_OWN, s, own[l]);
            s = eq(CF_EQ_DIM_CROSS, s, w[l]);
        }
        eq(CF_EQ_DIM_DRY, s, d);
        for (int i = 0; i < B; i++) {
            L[i] = d[i] + eff * (w[1][i] - c->ownPad * own[0][i]);
            R[i] = d[i] + eff * (w[0][i] - c->ownPad * own[1][i]);
        }
        return;
    }
    const float gl = buses == 2 ? eff : eff * c->wetL[0], gr = buses == 2 ? eff : eff * c->wetR[0];
    const float *wr = w[buses - 1];
    for (int i = 0; i < B; i++) { L[i] = c->dryL * d[i] + gl * w[0][i]; R[i] = c->dryR * d[i] + gr * wr[i]; }
}

/* ---- flanger ------------------------------------------------------------------- *
 * In the style of the Boss BF-2: 1024-stage BBD, 1..13 ms [PUB, effectsdatabase.com], the clock swept
 * in frequency.  Resonance and filters [EST] (filters: the Dimension D's).  Left dry + wet, right dry - wet. */
#define FL_LO 1.0f
#define FL_HI 13.0f
#define FL_RES 0.55f
static float flanger_ms(float depth, float lfo) {
    const float a = 1.0f / FL_HI, b = 1.0f / FL_LO;
    return 1.0f / (0.5f * (a + b) + 0.5f * depth * lfo * (b - a));
}
static void flanger(uf_mod *m, const float *in, float *L, float *R) {
    const float eff = 2.0f * m->k[2], res = FL_RES * cl_min(eff, 1.0f);
    m->ph = uf_wrap(m->ph + B * R_FS * m->hz);
    const float d = flanger_ms(m->k[1], uf_tri(m->ph)) * 0.001f * CL_FS;
    float w[B], x[B];
    rd(m, m->w, m->primed ? m->d[0] : d, d, w);                         /* never shorter than a block */
    m->d[0] = d; m->primed = true;
    bbd_run(&m->out[0], w);
    for (int i = 0; i < B; i++) x[i] = in[i] + res * w[i];
    bbd_run(&m->in, x);
    for (int i = 0; i < B; i++) { const float v = x[i]; x[i] = v > 1.5f ? 1.0f : v < -1.5f ? -1.0f : v - (4.0f / 27.0f) * v * v * v; }
    put(m, x);
    for (int i = 0; i < B; i++) { L[i] = in[i] + eff * w[i]; R[i] = in[i] - eff * w[i]; }
}

/* ---- phasers --------------------------------------------------------------------- */
/* four first-order all-pass stages with optional resonance around them, solved without delay */
static inline float ap_coef(float hz) {                 /* -1 at 0 Hz .. +1 */
    const float x = cl_min(hz, 0.3f * CL_FS) * PI_ * R_FS, q = x * x, t = x * (1.0f + q * (1.0f / 3.0f + q * (2.0f / 15.0f + q * (17.0f / 315.0f))));
    return (t - 1.0f) / (t + 1.0f);
}
static inline __attribute__((always_inline)) void four(float s[4], float a0[4], const float a1[4], float fb, const float *in, float *out, const bool res) {
    float a = a0[0], b = a0[1], c = a0[2], d = a0[3], s0 = s[0], s1 = s[1], s2 = s[2], s3 = s[3];
    const float da = (a1[0] - a) * (1.0f / B), db = (a1[1] - b) * (1.0f / B), dc = (a1[2] - c) * (1.0f / B), dd = (a1[3] - d) * (1.0f / B);
    float g = res ? 1.0f / (1.0f - fb * a * a * a * a) : 1.0f;
    const float dg = res ? (1.0f / (1.0f - fb * a1[0] * a1[0] * a1[0] * a1[0]) - g) * (1.0f / B) : 0.0f;
    for (int i = 0; i < B; i++) {
        a += da;
        float x = in[i];
        if (res) { g += dg; x = (x + fb * (((s0 * a + s1) * a + s2) * a + s3)) * g; }
        else { b += db; c += dc; d += dd; }
        const float y0 = a * x + s0;                   s0 = x - a * y0;
        const float k1 = res ? a : b, y1 = k1 * y0 + s1; s1 = y0 - k1 * y1;
        const float k2 = res ? a : c, y2 = k2 * y1 + s2; s2 = y1 - k2 * y2;
        const float k3 = res ? a : d, y3 = k3 * y2 + s3; s3 = y2 - k3 * y3;
        out[i] = y3;
    }
    s[0] = s0; s[1] = s1; s[2] = s2; s[3] = s3;
    for (int k = 0; k < 4; k++) a0[k] = a1[k];
}
static __attribute__((noinline)) void four_res(float s[4], float a0[4], const float a1[4], float fb, const float *in, float *out) { four(s, a0, a1, fb, in, out, true); }
static __attribute__((noinline)) void four_mix(float s[4], float a0[4], const float a1[4], const float *in, float *out) { four(s, a0, a1, 0.0f, in, out, false); }

/* MXR Phase 90: four stages of 47 nF into 24k with a JFET across it [PUB: ElectroSmash; structure: Eichas et al.,
 * DAFx-14].  A JFET's conductance follows its gate voltage linearly, so the corner frequency follows the triangle.
 * Smallest JFET resistance reached [EST], largest: pinched off.  Resonance is the later "block logo" type,
 * amount [EST]. */
#define P90_C   47e-9f
#define P90_R   24e3f
#define P90_ON  1750.0f                /* [EST]: upper notch tops out near 5 kHz, as their spectrogram shows */
#define P90_RES 0.25f
static float p90_hz(float lfo, float depth) {           /* lfo -1..1 -> corner of the four stages */
    const float g = 0.5f + 0.5f * depth * lfo;          /* 0: pinched off, 1: fully on */
    return (1.0f / P90_R + g * (1.0f / P90_ON)) * (1.0f / (2.0f * PI_ * P90_C));
}
/* EHX Small Stone, Color on: four OTA stages whose corner sweeps 40 Hz .. 2.5 kHz, a rounded triangle on a
 * logarithmic scale [PUB: figures after Kiiski, Esqueda, Valimaki, DAFx-16, as used in J. P. Cimalando's
 * StonePhaser]; feedback 0.5 from the same source. */
#define SS_LO  40.0f
#define SS_HI  2500.0f
#define SS_RES 0.5f
static float ss_hz(float lfo, float depth) {
    const float t = lfo * (1.16f - 0.16f * lfo * lfo);  /* slightly rounded corners */
    return 316.2f * expf(0.5f * 4.1351666f * depth * t);          /* sqrt(40 * 2500), ln(2500 / 40) */
}
static void phaser(uf_mod *m, const float *in, float *L, float *R) {
    const bool mxr = m->cur == UF_PHASE90;
    const float eff = 2.0f * m->k[2], res = mxr ? P90_RES : SS_RES;
    m->ph = uf_wrap(m->ph + B * R_FS * m->hz);
    float *o[2] = { L, R };
    for (int s = 0; s < 2; s++) {                       /* the right side is a second pedal a quarter turn behind */
        const float t = uf_tri(uf_wrap(m->ph + (s ? 0.75f : 0.0f)));
        const float a = ap_coef(mxr ? p90_hz(t, m->k[1]) : ss_hz(t, m->k[1])), a1[4] = { a, a, a, a };
        float a0[4], w[B];
        for (int k = 0; k < 4; k++) a0[k] = m->primed ? m->c[s] : a;
        four_res(m->ap[s], a0, a1, res, in, w);
        m->c[s] = a;
        for (int i = 0; i < B; i++) o[s][i] = in[i] + eff * w[i];
    }
    m->primed = true;
}

/* Shin-ei Uni-Vibe.  Capacitors, the photocells' lowest resistance and the top speed were measured on an original
 * by Darabundit, Wedelich, Bischoff, DAFx-19 [PUB].  4.7k in series with each cell [SCH].  The sweep up to
 * 60 times the lowest resistance, and the lamp's lag, are [EST]. */
static const float V_C[4] = { 15e-9f, 220e-9f, 470e-12f, 4.7e-9f }, V_R[4] = { 12.7e3f, 6.86e3f, 7.69e3f, 6.22e3f };
static void vibe(uf_mod *m, const float *in, float *L, float *R) {
    m->ph = uf_wrap(m->ph + B * R_FS * m->hz);
    const float drive = 0.5f + 0.5f * m->k[1] * uf_sin(m->ph);
    if (!m->primed) m->lamp = drive;
    m->lamp += (drive - m->lamp) * (drive > m->lamp ? 0.017f : 0.008f);  /* heats faster than it cools */
    const float up = expf(4.094f * (1.0f - m->lamp));                   /* ln 60 */
    float a1[4], w[B];
    for (int k = 0; k < 4; k++) {
        const float t = 1.0f / (2.0f * CL_FS * V_C[k] * (4.7e3f + V_R[k] * up));
        a1[k] = (t - 1.0f) / (t + 1.0f);
        if (!m->primed) m->c[k] = a1[k];
    }
    m->primed = true;
    four_mix(m->ap[0], m->c, a1, in, w);
    const float eff = 2.0f * m->k[2];
    for (int i = 0; i < B; i++) { L[i] = 0.7f * (in[i] + eff * w[i]); R[i] = 0.7f * (in[i] - eff * w[i]); }
}

/* ---- tremolos --------------------------------------------------------------------- */
/* Fender blackface: a neon lamp facing a photocell that shunts the signal [PUB: circuit].  The lamp only lights on
 * part of the cycle, the cell reacts fast and lets go slowly.  Times and depth [EST]. */
#define OPTO_MAX 12.0f                 /* attenuation at full depth: 1 + this = 22 dB */
static void opto(uf_mod *m, const float *in, float *L, float *R) {
    m->ph = uf_wrap(m->ph + B * R_FS * m->hz);
    const float l = cl_max((uf_sin(m->ph) + 0.25f) * 0.8f, 0.0f);
    m->lamp += (l - m->lamp) * (l > m->lamp ? 0.105f : 0.0166f);        /* 3 and 20 ms */
    const float g1 = uf_lerp(1.0f, 1.0f / (1.0f + OPTO_MAX * m->k[1] * m->k[1] * m->lamp), m->k[2]);
    float g = m->primed ? m->g[0] : g1;
    const float dg = (g1 - g) * (1.0f / B);
    for (int i = 0; i < B; i++) { g += dg; L[i] = R[i] = g * in[i]; }
    m->g[0] = g1; m->primed = true;
}
/* Fender brownface "harmonic vibrato": lows and highs swell in turn [PUB: principle].  Split frequency [EST].
 * The right side runs a quarter turn behind. */
#define HARM_HZ 700.0f
static void harmonic(uf_mod *m, const float *in, float *L, float *R) {
    m->ph = uf_wrap(m->ph + B * R_FS * m->hz);
    const float d = m->k[1] * m->k[2], t = HARM_HZ * PI_ * R_FS, k = t / (1.0f + t);
    const float a = uf_sin(m->ph), b = uf_sin(uf_wrap(m->ph + 0.75f));
    const float n[4] = { 1.0f - 0.5f * d * (1.0f + a), 1.0f - 0.5f * d * (1.0f - a), 1.0f - 0.5f * d * (1.0f + b), 1.0f - 0.5f * d * (1.0f - b) };
    float g[4], s[4], z = m->lp[0];
    for (int j = 0; j < 4; j++) { g[j] = m->primed ? m->g[j] : n[j]; s[j] = (n[j] - g[j]) * (1.0f / B); m->g[j] = n[j]; }
    for (int i = 0; i < B; i++) {
        const float v = k * (in[i] - z), lo = v + z, hi = in[i] - lo;
        z = lo + v;
        for (int j = 0; j < 4; j++) g[j] += s[j];
        L[i] = g[0] * lo + g[1] * hi; R[i] = g[2] * lo + g[3] * hi;
    }
    m->lp[0] = z; m->primed = true;
}

/* ---- rotary speaker ------------------------------------------------------------------ *
 * Leslie 122/147: split at 800 Hz [PUB], horn 48..400 rpm, drum 40..340 rpm [PUB].  The turning horn moves towards
 * each microphone and away again: a delay of radius / speed of sound, louder and brighter when it points there.
 * Radius, run-up times, directivity and the one cabinet reflection are [EST]. */
#define ROT_R    25.0f                 /* samples: 0.18 m / 343 m/s */
#define ROT_BASE (ROT_R + 22.0f)
#define ROT_WALL 71.0f
static void rotary(uf_mod *m, const float *in, float *L, float *R) {
    if (!m->primed) { m->spin[0] = m->hz; m->spin[1] = 0.85f * m->hz; }
    m->spin[0] += (m->hz - m->spin[0]) * (B * R_FS / 0.5f);             /* the drum is heavier than the horn */
    m->spin[1] += (0.85f * m->hz - m->spin[1]) * (B * R_FS / 2.0f);
    m->ph = uf_wrap(m->ph + B * R_FS * m->spin[0]);
    m->ph2 = uf_wrap(m->ph2 + B * R_FS * m->spin[1]);
    const float dep = m->k[1], mix = m->k[2], t = 800.0f * PI_ * R_FS, a1 = 1.0f / ((1.0f + t) * (1.0f + t)), a2 = t * a1;
    float lo[B], hi[B], z0 = m->lp[0], z1 = m->lp[1];
    for (int i = 0; i < B; i++) {                       /* 12 dB/octave; low minus high is flat */
        const float v3 = in[i] - z1, v1 = a1 * z0 + a2 * v3, v2 = z1 + t * v1;
        z0 = v1 + v1 - z0; z1 = v2 + v2 - z1;
        lo[i] = v2; hi[i] = in[i] - 2.0f * v1 - v2;
    }
    m->lp[0] = z0; m->lp[1] = z1;
    const uint32_t at = m->w;
    put(m, hi);
    float *o[2] = { L, R };
    for (int s = 0; s < 2; s++) {                       /* two microphones, a quarter turn apart */
        const float c = uf_sin(uf_wrap(m->ph + (s ? 0.25f : 0.0f))), e = uf_sin(uf_wrap(m->ph2 + (s ? 0.25f : 0.0f)));
        const float d = ROT_BASE - ROT_R * dep * c, dw = ROT_BASE + ROT_WALL + ROT_R * dep * c;
        const float n[3] = { 1.0f - 0.32f * dep * (1.0f - c), 1.0f - 0.45f * dep * (1.0f - c), 1.0f - 0.25f * dep * (1.0f - e) };
        float h[B], w[B], g[3], k[3], lp = m->lp[2 + s];
        if (!m->primed) { m->d[s] = d; m->d[2 + s] = dw; for (int j = 0; j < 3; j++) m->c[s * 3 + j] = n[j]; }
        for (int j = 0; j < 3; j++) { g[j] = m->c[s * 3 + j]; k[j] = (n[j] - g[j]) * (1.0f / B); m->c[s * 3 + j] = n[j]; }
        rd(m, at, m->d[s], d, h); m->d[s] = d;
        rd(m, at, m->d[2 + s], dw, w); m->d[2 + s] = dw;
        for (int i = 0; i < B; i++) {
            for (int j = 0; j < 3; j++) g[j] += k[j];
            lp += 0.28f * (h[i] - lp);                  /* above 2.5 kHz the horn beams */
            o[s][i] = in[i] + mix * (g[2] * lo[i] - g[0] * (lp + g[1] * (h[i] - lp)) - 0.3f * w[i] - in[i]);
        }
        m->lp[2 + s] = lp;
    }
    m->primed = true;
}

/* ---- control ---------------------------------------------------------------------------- */
#define FADE (B / (0.008f * CL_FS))
static void enter(uf_mod *m) {                          /* audio side, silent at this point */
    uf_zero(m->ring, sizeof m->ring);
    memset(m->eq, 0, sizeof m->eq); memset(m->ap, 0, sizeof m->ap); memset(m->lp, 0, sizeof m->lp);
    m->fb = m->lamp = 0.0f; m->env = m->envw[0] = m->envw[1] = COMP_REF;
    m->ph = m->ph2 = 0.0f; m->w = 0; m->primed = false; m->rateKnob = -1.0f; m->warm = 45;        /* 15 ms to fill the delay before it is heard */
    for (int i = 0; i < 3; i++) m->k[i] = m->knob[i];
    if (m->cur <= UF_SCF || m->cur == UF_FLANGER) {
        const cf_unit *u = &CF_UNITS[m->cur == UF_FLANGER ? CF_DIMD : U[m->cur].cf];
        memset(&m->in, 0, sizeof m->in); memset(m->out, 0, sizeof m->out);
        bbd_design(&m->in, &CF_BBD_FILTERS[u->bfIn]);
        bbd_design(&m->out[0], &CF_BBD_FILTERS[u->bfOut]);
        m->out[1] = m->out[0];
    }
}
void uf_mod_init(uf_mod *m) {
    memset(m, 0, sizeof *m);
    m->knob[0] = 0.3f; m->knob[1] = m->knob[2] = 0.5f;
    enter(m);
}
void uf_mod_run(uf_mod *m, const float *in, float *l, float *r, float *mono, int n) {
    for (; n >= B; n -= B, in += B, l += B, r += B, mono += B) {
        const float goal = m->on && m->type == m->cur ? 1.0f : 0.0f;
        if (goal == 0.0f && m->fade <= 0.0f) {
            if (m->type != m->cur || m->primed) { m->cur = m->type < UF_MOD_COUNT ? m->type : 0; enter(m); }
            for (int i = 0; i < B; i++) l[i] = r[i] = mono[i] = in[i];
            continue;
        }
        for (int i = 0; i < 3; i++) { const float e = m->knob[i] - m->k[i]; m->k[i] = fabsf(e) < 1e-5f ? m->knob[i] : m->k[i] + 0.0165f * e; }
        if (m->rateKnob != m->k[0]) { m->rateKnob = m->k[0]; m->hz = uf_mod_hz(m->cur, m->k[0]); }
        float L[B], R[B], sum = 0.0f;
        switch (m->cur) {
        case UF_UNIVIBE:    vibe(m, in, L, R); break;
        case UF_FLANGER:    flanger(m, in, L, R); break;
        case UF_PHASE90: case UF_SMALLSTONE: phaser(m, in, L, R); break;
        case UF_OPTO:       opto(m, in, L, R); break;
        case UF_HARMONIC:   harmonic(m, in, L, R); break;
        case UF_ROTARY:     rotary(m, in, L, R); break;
        default:            chorus(m, in, L, R); sum = m->cur == UF_CE1 ? 0.8f : cfm(m->cur)->monoSum; break;
        }
        /* the effect fades to the clean signal around every change; mono is one of the two sides, or
         * their sum where dry and wet come out separately */
        const float t = U[m->cur].trim, f0 = m->fade, f1 = m->warm ? 0.0f : uf_ramp(f0, goal, FADE);
        if (m->warm) m->warm--;
        m->fade = f1;
        const float ml = t * (sum > 0.0f ? sum : 1.0f), mr = t * sum;
        if (f0 == 1.0f && f1 == 1.0f)
            for (int i = 0; i < B; i++) { l[i] = t * L[i]; r[i] = t * R[i]; mono[i] = ml * L[i] + mr * R[i]; }
        else {
            float f = f0; const float df = (f1 - f0) * (1.0f / B);
            for (int i = 0; i < B; i++) {
                f += df;
                const float x = in[i], a = L[i], b = R[i];
                l[i] = x + f * (t * a - x); r[i] = x + f * (t * b - x); mono[i] = x + f * (ml * a + mr * b - x);
            }
        }
    }
}
