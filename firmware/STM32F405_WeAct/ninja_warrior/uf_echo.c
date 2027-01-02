#include "uf_util.h"
#include "uf_echo.h"
#include <string.h>
/* [PUB] published figure   [EST] estimate */
#define B 8                            /* control step, samples at fs/2 */
#define MS (0.001f * CL_FS2)

const char *const UF_ECHO_NAME[UF_ECHO_COUNT] = { "DD-2", "SDE-3000", "DM-2", "PINGPONG", "DUAL 3:4", "TAPE", "REVERSE" };
typedef struct {
    float lp;          /* treble limit of every repeat, Hz          */
    float hp;          /* low cut, Hz                               */
    bool  digital;     /* 12 bits behind a 2:1 compander            */
    float rate, depth; /* modulation: Hz, ms at Mod = 10            */
} voice;
static const voice V[UF_ECHO_COUNT] = {
    [UF_DD2]      = { 7000.0f, 40.0f, true, 0.8f, 2.0f },       /* 12 bit, companded, 40 Hz - 7 kHz [PUB] */
    [UF_SDE3000]  = { 10500.0f, 10.0f, true, 0.6f, 3.0f },      /* 12 bit, triangle modulation [PUB]; 17 kHz on the original */
    [UF_DM2]      = { 2800.0f, 60.0f, false, 0.9f, 2.0f },      /* bucket brigade [EST] */
    [UF_PINGPONG] = { 9000.0f, 40.0f, true, 0.6f, 2.0f },
    [UF_DUAL]     = { 9000.0f, 40.0f, true, 0.6f, 2.0f },
    /* A motor-driven tape echo.  Every pass goes through the heads again: a low bump, lost treble and a
     * tape that saturates.  Wow lies between 0.1 and 10 Hz, flutter above [PUB]; all figures here [EST]. */
    [UF_TAPE]     = { 4200.0f, 45.0f, false, 0.75f, 1.0f },
    [UF_REVERSE]  = { 9000.0f, 40.0f, true, 0.0f, 0.0f },
};
#define TAPE_FLUTTER 9.3f              /* Hz [EST] */
#define TAPE_BUMP    0.18f             /* +1.4 dB around 95 Hz [EST] */
#define REV_EDGE     0.125f            /* crossfade of the reversed pieces, share of Time */

float uf_echo_max_ms(int t) { return t == UF_PINGPONG ? 590.0f : t == UF_REVERSE ? 530.0f : 1190.0f; }

static void begin(uf_echo *e) {        /* no need to clear 58 KB: `filled` keeps old sound silent */
    e->cur = e->type < UF_ECHO_COUNT ? e->type : 0;
    memset(e->lp, 0, sizeof e->lp); memset(e->bump, 0, sizeof e->bump);
    e->env = e->hp = e->ph = e->ph2 = e->drift = e->rnd = 0.0f; e->md = 0.0f;
    e->filled = 0; e->begun = false; e->restart = false;
    e->head[0] = 0.0f; e->head[1] = 1.0f;
}
void uf_echo_init(uf_echo *e) {
    uf_zero(e, sizeof *e);
    e->ms = 400.0f; e->fb = 0.3f; e->rng = 1; e->mute = 1.0f;
    begin(e);
}

/* cubic read, delay gliding from d0 by dd per sample */
static void rd(const uf_echo *e, float d0, float dd, float *o) {
    if (d0 + (float)B * cl_max(dd, 0.0f) + 4.0f > (float)e->filled) { for (int i = 0; i < B; i++) o[i] = 0.0f; return; }
    float p = (float)e->w - d0;
    if (p < 0.0f) p += (float)UF_ECHO_LEN;
    const float dp = 1.0f - dd;
    for (int i = 0; i < B; i++) {
        if (p >= (float)UF_ECHO_LEN) p -= (float)UF_ECHO_LEN;
        const int32_t n = (int32_t)p;
        const float f = p - (float)n;
        const int16_t *s = e->line + n;                 /* s[1] is sample n */
        const float a = (float)s[0], b = (float)s[1], c = (float)s[2], d = (float)s[3];
        const float c1 = 0.5f * (c - a), c3 = 0.5f * (d - a) + 1.5f * (b - c), c2 = c - b - c1 - c3;
        o[i] = (b + f * (c1 + f * (c2 + f * c3))) * (1.0f / 32768.0f);
        p += dp;
    }
}
/* two pieces read backwards, half overlapping only at their edges: the distance grows by 2 a sample */
static void backwards(uf_echo *e, float T, float y[2][B], float *raw) {
    const float span = 1.0f + REV_EDGE, dh = 1.0f / T;
    for (int i = 0; i < B; i++) y[0][i] = y[1][i] = raw[i] = 0.0f;
    for (int h = 0; h < 2; h++) {
        float ph = e->head[h];                          /* 0 .. 2, sounding below 1 + REV_EDGE */
        for (int i = 0; i < B; i++) {
            if (ph < span) {
                const uint32_t d = 2u + 2u * (uint32_t)(ph * T);
                if (d < e->filled) {
                    int32_t n = (int32_t)(e->w + (uint32_t)i) - (int32_t)d; if (n < 0) n += UF_ECHO_LEN;
                    float g = ph < REV_EDGE ? ph * (1.0f / REV_EDGE) : ph > 1.0f ? (span - ph) * (1.0f / REV_EDGE) : 1.0f;
                    g = g * g * (3.0f - 2.0f * g);
                    const float v = g * (float)e->line[n + 1] * (1.0f / 32768.0f);
                    y[h][i] += v; raw[i] += v;
                }
            }
            ph += dh; if (ph >= 2.0f) ph -= 2.0f;
        }
        e->head[h] = ph;
    }
}

static void block(uf_echo *e, const float *in, float *l, float *r) {
    const bool change = e->type != e->cur || e->restart;
    const bool held = e->freeze && e->fz > 0.0f;
    if (change && !held) {                              /* fade out, then start empty as the new unit */
        e->mute -= (float)B * (1.0f / (0.01f * CL_FS2));
        if (e->mute <= 0.0f) { e->mute = 0.0f; begin(e); }
    }
    const float mute0 = e->mute > 0.0f ? e->mute : 0.0f;
    if (!change || held) e->mute = cl_min(mute0 + (float)B * (1.0f / (0.01f * CL_FS2)), 1.0f);
    const float mute1 = e->mute > 0.0f ? e->mute : 0.0f;

    const int id = e->cur;
    const voice *v = &V[id];
    const bool tape = id == UF_TAPE, rev = id == UF_REVERSE;
    float want = cl_clamp(e->ms, 10.0f, uf_echo_max_ms(id)) * MS;
    if (!e->begun) { e->t = want; e->k = e->fb; e->m = e->mod; e->begun = true; }
    /* freeze: whole-sample delay, nothing recorded, no filter, no loss */
    const float fz0 = e->fz;
    e->fz = uf_ramp(fz0, e->freeze ? 1.0f : 0.0f, (float)B / (0.015f * CL_FS2));
    const bool solid = fz0 >= 1.0f && e->fz >= 1.0f;
    if (e->freeze) want = (float)(int32_t)(e->t + 0.5f);
    float dt = (want - e->t) * (1.0f / (0.08f * CL_FS2));
    dt = cl_clamp(dt, -0.5f, 0.5f);                     /* glides like tape when Time moves */
    if (fabsf(want - e->t) < 0.02f) { e->t = want; dt = 0.0f; }
    if (e->freeze && fabsf(want - e->t) <= 0.52f) dt = (want - e->t) * (1.0f / (float)B);
    const float t0 = e->t;
    e->t += (float)B * dt;
    e->k += (float)B * 0.002f * (e->fb - e->k);
    e->m += (float)B * 0.002f * (e->mod - e->m);

    /* modulation: always longer, never shorter than T */
    e->ph = uf_wrap(e->ph + (float)B * v->rate * (1.0f / CL_FS2));
    float md;
    if (tape) {
        e->ph2 = uf_wrap(e->ph2 + (float)B * TAPE_FLUTTER * (1.0f / CL_FS2));
        e->rng = e->rng * 1664525u + 1013904223u;       /* slow drift of the transport */
        e->rnd += 0.004f * ((float)(int32_t)e->rng * (1.0f / 2147483648.0f) - e->rnd);
        e->drift += 0.004f * (e->rnd - e->drift);
        md = e->m * v->depth * MS * (1.0f + 0.5f * uf_sin(e->ph) + 0.035f * uf_sin(e->ph2) + 6.0f * e->drift);
    } else md = e->m * v->depth * MS * (1.0f + uf_tri(e->ph));
    md *= 1.0f - e->fz;
    if (!e->filled) e->md = md;
    const float md0 = e->md, dm = (md - md0) * (1.0f / B);
    e->md = md;

    float y[2][B], raw[B];
    const int taps = id == UF_PINGPONG || id == UF_DUAL ? 2 : 1;
    if (rev) backwards(e, e->t, y, raw);
    else for (int q = 0; q < taps; q++) {               /* second tap: ping-pong at 2T, dual at 3/4 T */
        const float s = q == 0 ? 1.0f : id == UF_PINGPONG ? 2.0f : 0.75f;
        rd(e, s * t0 + md0, s * dt + dm, y[q]);
        if (q == 0 || id == UF_PINGPONG) memcpy(raw, y[q], sizeof raw);
    }

    if (tape) {                                         /* head bump: band-pass added on top */
        const float g = 95.0f * 3.14159265f / CL_FS2, a1 = 1.0f / (1.0f + g * (g + 1.0f)), a2 = g * a1;
        float z0 = e->bump[0], z1 = e->bump[1];
        for (int i = 0; i < B; i++) {
            const float v3 = y[0][i] - z1, v1 = a1 * z0 + a2 * v3, v2 = z1 + g * v1;
            z0 = v1 + v1 - z0; z1 = v2 + v2 - z1;
            y[0][i] += TAPE_BUMP * v1;
        }
        e->bump[0] = z0; e->bump[1] = z1;
    }
    /* two-pole low-pass (state variable, Butterworth); tan by series, good to 1e-3 below 11 kHz */
    const float w = 3.14159265f * v->lp / CL_FS2, c = 1.57079633f - w;
    const float g = w < 0.8f ? w * (1.0f + w * w * (1.0f / 3.0f + w * w * (2.0f / 15.0f + w * w * 0.054f))) : 1.0f / (c * (1.0f + c * c * (1.0f / 3.0f + c * c * (2.0f / 15.0f + c * c * 0.054f))));
    const float a1 = 1.0f / (1.0f + g * (g + 1.41421356f)), a2 = g * a1;
    for (int q = 0; q < (rev ? 2 : taps); q++) {
        float z0 = e->lp[q][0], z1 = e->lp[q][1];
        for (int i = 0; i < B; i++) {
            const float v3 = y[q][i] - z1, v1 = a1 * z0 + a2 * v3, v2 = z1 + g * v1;
            z0 = v1 + v1 - z0; z1 = v2 + v2 - z1;
            y[q][i] = v2;
        }
        e->lp[q][0] = z0; e->lp[q][1] = z1;
    }

    /* what goes back into the line */
    float x[B];
    const float k = tape ? 0.88f * e->k : e->k, hpk = 6.2831853f * v->hp / CL_FS2;
    if (rev) for (int i = 0; i < B; i++) x[i] = k * (y[0][i] + y[1][i]);
    else if (id == UF_PINGPONG) for (int i = 0; i < B; i++) { x[i] = k * k * y[1][i]; y[1][i] *= uf_lerp(k, 1.0f, e->fz); }
    else for (int i = 0; i < B; i++) x[i] = k * y[0][i];
    float hp = e->hp;
    float open = cl_min((float)e->filled * (1.0f / 256.0f), 1.0f);   /* an echo must not begin with a step */
    const float dop = open < 1.0f ? 1.0f / 256.0f : 0.0f;
    for (int i = 0; i < B; i++) { const float u = open * in[i]; open += dop; hp += hpk * (u - hp); x[i] += u - hp; }
    e->hp = hp;
    if (v->digital) {                                   /* 12 bits behind a 2:1 compander: the step follows the level */
        const float q = (1.0f / 2048.0f) * sqrtf(e->env + 1e-5f), iq = 1.0f / q;
        float env = e->env;
        for (int i = 0; i < B; i++) {
            env += 0.02f * (fabsf(x[i]) - env);
            const float u = x[i] * iq;
            x[i] = fabsf(u) < 1.0f ? 0.0f : q * (float)(int32_t)(u + (u < 0.0f ? -0.5f : 0.5f));     /* dies out completely */
        }
        e->env = env;
    } else {
        const float s = tape ? 1.5f : 1.0f / 0.7f, is = 1.0f / s;      /* tape and bucket brigade run out of headroom softly */
        for (int i = 0; i < B; i++) x[i] = is * cl_tanh(s * x[i]);
    }

    int16_t *p = e->line + 1 + e->w;                    /* w is a multiple of B, so is the length */
    if (rev) {                                          /* freeze: the whole line stays as it is */
        if (e->fz > 0.0f) {
            const bool old = e->filled >= UF_ECHO_LEN;
            for (int i = 0; i < B; i++) p[i] = uf_s16(32768.0f * (1.0f - e->fz) * x[i] + e->fz * (old ? (float)p[i] : 0.0f));
        } else for (int i = 0; i < B; i++) p[i] = uf_s16(32768.0f * x[i]);
    } else if (solid) for (int i = 0; i < B; i++) p[i] = uf_s16r(32768.0f * raw[i]);
    else if (fz0 > 0.0f || e->fz > 0.0f) for (int i = 0; i < B; i++) p[i] = uf_s16(32768.0f * uf_lerp(x[i], raw[i], uf_lerp(fz0, e->fz, (float)i * (1.0f / B))));
    else for (int i = 0; i < B; i++) p[i] = uf_s16(32768.0f * x[i]);
    e->w += B; if (e->w >= UF_ECHO_LEN) e->w = 0;
    if (e->w == B) { e->line[UF_ECHO_LEN + 1] = e->line[1]; e->line[UF_ECHO_LEN + 2] = e->line[2]; }
    if (e->w == 0) e->line[0] = e->line[UF_ECHO_LEN];
    if (e->filled < UF_ECHO_LEN) e->filled += B;

    float m = mute0; const float dmu = (mute1 - mute0) * (1.0f / B);
    if (rev) {                                          /* Mod spreads the pieces left and right */
        const float wide = 0.5f * e->m;
        for (int i = 0; i < B; i++) {
            m += dmu;
            const float a = y[0][i], b = y[1][i];
            l[i] = m * (a + b + wide * (a - b)); r[i] = m * (a + b + wide * (b - a));
        }
    } else for (int i = 0; i < B; i++) { m += dmu; l[i] = m * y[0][i]; r[i] = m * y[taps - 1][i]; }
}
void uf_echo_run(uf_echo *e, const float *in, float *l, float *r, int n) {
    for (int i = 0; i + B <= n; i += B) block(e, in + i, l + i, r + i);
}
