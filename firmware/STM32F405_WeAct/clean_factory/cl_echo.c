#include "cl_echo.h"
#include "cl_util.h"
#include "ifx_mix.h"
#include <string.h>

typedef struct {
    float lp;          /* treble limit of every repeat, Hz          */
    float hp;          /* low cut, Hz                               */
    float bits;        /* converter steps, 0 = analogue             */
    float rate, depth; /* modulation: Hz, ms at Mod = 10            */
} voice;
static const voice V[CL_ECHOES] = {
    /* Boss DD-2: 12 bit, companded, 40 Hz - 7 kHz [PUB]; no modulation on the original */
    [CL_DD2]      = { 7000.0f, 40.0f, 2048.0f, 0.8f, 2.0f },
    /* Roland SDE-3000: 12 bit companded, triangle modulation [PUB].  The original reaches
     * 17 kHz; running at fs/2 stops this one near 10.5 kHz. */
    [CL_SDE3000]  = { 10500.0f, 10.0f, 2048.0f, 0.6f, 3.0f },
    /* Boss DM-2: bucket brigade, dark.  Filters and wobble are estimates [EST] */
    [CL_DM2]      = { 2800.0f, 60.0f, 0.0f, 0.9f, 2.0f },
    /* two rack delays: see cl_echo_run */
    [CL_PINGPONG] = { 9000.0f, 40.0f, 2048.0f, 0.6f, 2.0f },
    [CL_DUAL]     = { 9000.0f, 40.0f, 2048.0f, 0.6f, 2.0f },
};

float cl_echo_max_ms(uint8_t t) { return t == CL_PINGPONG ? 590.0f : 1190.0f; }

void cl_echo_clear(cl_echo *e) {
    memset(e->line, 0, sizeof e->line);
    memset(e->lp, 0, sizeof e->lp);
    e->env = e->hp = 0.0f;
    e->t = -1.0f;                                   /* jump to the new time */
}
void cl_echo_init(cl_echo *e) {
    memset(e, 0, sizeof *e);
    e->ms = 400.0f; e->fb = 0.3f; e->t = -1.0f;
}

/* cubic (Hermite) read, d >= 2: linear interpolation would dull the treble at this rate */
static inline float rd(const cl_echo *e, float d) {
    float p = (float)e->w - d;
    if (p < 0.0f) p += (float)CL_ECHO_LEN;
    int32_t i = (int32_t)p;
    const float f = p - (float)i;
    float s[4];
    if (i >= 1 && i < (int32_t)CL_ECHO_LEN - 2) {
        for (int k = 0; k < 4; k++) s[k] = (float)e->line[i - 1 + k];
    } else {
        for (int k = 0; k < 4; k++) s[k] = (float)e->line[((uint32_t)(i - 1 + k) + CL_ECHO_LEN) % CL_ECHO_LEN];
    }
    const float c1 = 0.5f * (s[2] - s[0]), c3 = 0.5f * (s[3] - s[0]) + 1.5f * (s[1] - s[2]), c2 = s[2] - s[1] - c1 - c3;
    return (1.0f / 32768.0f) * (s[1] + f * (c1 + f * (c2 + f * c3)));
}

void cl_echo_run(cl_echo *e, const float *in, float *l, float *r, int n) {
    if (e->type != e->cur) {                        /* fade out, clear, start as the new unit */
        e->mute -= (float)n * (1.0f / (0.01f * CL_FS2));
        if (e->mute <= 0.0f) { e->cur = e->type; cl_echo_clear(e); }
    }
    const bool go = e->type == e->cur;
    const voice *v = &V[e->cur];
    const float want = cl_clamp(e->ms, 10.0f, cl_echo_max_ms(e->cur)) * 0.001f * CL_FS2;
    if (e->t < 0.0f) { e->t = want; e->k = e->fb; e->m = e->mod; }

    /* two-pole low-pass (TPT state variable filter, Butterworth) */
    const float g = tanf(3.14159265f * v->lp / CL_FS2), a1 = 1.0f / (1.0f + g * (g + 1.41421356f)), a2 = g * a1;
    const float hpk = 6.2831853f * v->hp / CL_FS2, step = 1.0f / 2048.0f;
    const float dph = v->rate / CL_FS2, depth = v->depth * 0.001f * CL_FS2;
    const int taps = e->cur >= CL_PINGPONG ? 2 : 1;

    for (int i = 0; i < n; i++) {
        float dt = (want - e->t) * (1.0f / (0.08f * CL_FS2));
        e->t += cl_clamp(dt, -0.5f, 0.5f);          /* glides like tape when Time moves */
        e->k += 0.002f * (e->fb - e->k);
        e->m += 0.002f * (e->mod - e->m);
        e->mute = go ? cl_min(e->mute + 1.0f / (0.01f * CL_FS2), 1.0f) : e->mute;
        e->ph += dph; if (e->ph >= 1.0f) e->ph -= 1.0f;
        const float tri = e->ph < 0.5f ? 4.0f * e->ph - 1.0f : 3.0f - 4.0f * e->ph;
        const float md = e->m * depth * (1.0f + tri) + 2.0f;

        float y[2];
        for (int q = 0; q < taps; q++) {
            /* second tap: ping-pong at 2T, dual at 3/4 T */
            const float T = q == 0 ? e->t : e->cur == CL_PINGPONG ? 2.0f * e->t : 0.75f * e->t;
            const float x = rd(e, T + md);
            float *z = e->lp[q];
            const float v1 = a1 * z[0] + a2 * (x - z[1]), v2 = z[1] + g * v1;
            z[0] = 2.0f * v1 - z[0]; z[1] = 2.0f * v2 - z[1];
            y[q] = v2;
        }
        float fb;
        if (e->cur == CL_PINGPONG) { fb = e->k * e->k * y[1]; y[1] *= e->k; }
        else { fb = e->k * y[0]; if (taps == 1) y[1] = y[0]; }

        float x = in[i];
        e->hp += hpk * (x - e->hp);
        x = x - e->hp + fb;
        if (v->bits > 0.0f) {                       /* 12 bits behind a 2:1 compander: the step follows the level */
            e->env += 0.02f * (fabsf(x) - e->env);
            const float q = step * sqrtf(e->env + 1e-5f), c = x / q;
            x = q * (float)(int32_t)(c + (c < 0.0f ? -0.5f : 0.5f));
            if (fabsf(x) < q) x = 0.0f;             /* repeats die out completely */
        } else {
            x = 0.7f * cl_tanh(x * (1.0f / 0.7f));  /* bucket brigade runs out of headroom softly */
        }
        e->line[e->w] = IFX_FToS16(x);
        if (++e->w >= CL_ECHO_LEN) e->w = 0;
        const float m = e->mute > 0.0f ? e->mute : 0.0f;
        l[i] = m * y[0]; r[i] = m * y[1];
    }
}
