#include "cl_comp.h"
#include "cl_util.h"
#include <string.h>

#define VFS        1.5f        /* PCM1808 full scale, volts peak                                [PUB] */
#define REF        0.15f       /* a firmly played guitar, sine peak re full scale (0.22 V)      [EST] */
#define FADE       (1.0f / (0.006f * CL_FS))

/* ---- MXR Dyna Comp, from R. G. Keen's schematic ----------------------------- *
 * The OTA's differential input is the 2k trimmer; 15k||10n + 1u load its other end.
 * So treble is boosted into the OTA (zero 1.06 kHz) and cut again by its 150k||1n
 * load (pole 1.06 kHz).  The output is peak-clamped onto two transistors which
 * discharge the 10u control capacitor; only 150k recharges it: fast attack, slow
 * release, and a gain that depends on the capacitor alone.                        */
#define D_R   15e3f            /* [SCH] */
#define D_C   10e-9f           /* [SCH] */
#define D_RT  2e3f             /* [SCH] */
#define D_C2  1e-6f            /* [SCH] */
#define D_RL  150e3f           /* [SCH] */
#define D_CL  1e-9f            /* [SCH] */
#define D_TAU 1.5f             /* [SCH] 150k * 10u                                                     */
#define D_VCC 9.0f             /* [SCH] */
#define D_VBE 0.6f
#define D_2VT 0.0517f
#define D_DIS 0.4f             /* beta 400 [EST] * 10n / 10u [SCH]: volts off the 10u per volt clipped */
#define D_TRIM 0.25f           /* loudness match, tools/clean_factory/test.py                          */

static void dyna_init(cl_comp *c) {
    /* H(s) = (A s^2 + B s) / (A s^2 + D s + 1), bilinear */
    const float A = D_RT * D_C2 * D_R * D_C, B = D_RT * D_C2, D = B + D_C2 * D_R + D_R * D_C, K = 2.0f * CL_FS;
    const float n = 1.0f / (A * K * K + D * K + 1.0f);
    c->b0 = (A * K * K + B * K) * n; c->b1 = -2.0f * A * K * K * n; c->b2 = (A * K * K - B * K) * n;
    c->a1 = (2.0f - 2.0f * A * K * K) * n; c->a2 = (A * K * K - D * K + 1.0f) * n;
}
static void dyna(cl_comp *c, const float *in, float *out, int n) {
    const float dt = 1.0f / CL_FS, kl = 1.0f - 0.8705f;      /* exp(-dt / 150 us) = 0.8705 */
    const float rc = dt / D_TAU, leak = dt / 0.01f;          /* 1M * 10n */
    const float hp = 0.99308f;                               /* 50n into 60k: 53 Hz */
    const float rI = 1.0f / (27e3f + c->rs);                 /* [SCH] 27k + 500k Sensitivity pot */
    float vc = c->vc, vo = c->vo, z1 = c->z1, z2 = c->z2;
    for (int i = 0; i < n; i++) {
        const float x = in[i] * VFS;
        const float vd = c->b0 * x + z1;
        z1 = c->b1 * x - c->a1 * vd + z2;
        z2 = c->b2 * x - c->a2 * vd;
        const float iabc = vc > 1.3f ? (vc - 1.3f) * rI : 0.0f;
        vo += kl * (iabc * D_RL * cl_tanh(vd * (1.0f / D_2VT)) - vo);
        vo = cl_clamp(vo, -2.3f, 2.3f);                      /* phase splitter runs out of voltage */
        vc += (D_VCC - vc) * rc;
        for (int p = 0; p < 2; p++) {
            const float s = p ? -vo : vo, k = p ? 0.19f : 1.0f;  /* collector side: 10k into 10n */
            float vb = s + c->w[p];
            c->w[p] -= vb * leak;
            if (vb < -D_VBE) c->w[p] += k * (-D_VBE - vb);
            else if (vb > D_VBE) { c->w[p] -= k * (vb - D_VBE); vc -= D_DIS * k * (vb - D_VBE); }
        }
        if (vc < 0.05f) vc = 0.05f;
        c->hp += (1.0f - hp) * (vo - c->hp);
        out[i] = (vo - c->hp) * (0.833f / VFS * D_TRIM * 2.0f);
    }
    c->vc = vc; c->vo = vo; c->z1 = z1; c->z2 = z2;
}

/* ---- dbx 160X/XT ------------------------------------------------------------- *
 * RMS detector in the log domain.  Release 125 dB/s [PUB] means a 34.7 ms time
 * constant; that alone also gives the published 15 / 5 / 3 ms attack for 10 / 20 /
 * 30 dB steps.                                                                    */
#define X_TAU   0.0347f
#define X_RATIO 4.0f           /* [EST] the original has a knob    */
#define X_KNEE  10.0f          /* [EST] OverEasy width, dB         */
static float dbx_gr(float lvl, float thr) {
    const float o = lvl - thr, s = 1.0f - 1.0f / X_RATIO;
    if (o <= -0.5f * X_KNEE) return 0.0f;
    if (o >= 0.5f * X_KNEE) return -s * o;
    return -s * (o + 0.5f * X_KNEE) * (o + 0.5f * X_KNEE) / (2.0f * X_KNEE);
}
static void dbx(cl_comp *c, const float *in, float *out, int n) {
    const float k = 1.0f / (X_TAU * CL_FS);
    for (int i = 0; i < n; i++) c->ms += k * (in[i] * in[i] - c->ms);
    const float lvl = 4.342945f * logf(2.0f * c->ms + 1e-10f);      /* dB, sine peak re full scale */
    const float g = cl_db(dbx_gr(lvl, c->thr)) * c->makeup, d = (g - c->g) / (float)n;
    for (int i = 0; i < n; i++) { c->g += d; out[i] = in[i] * c->g; }
    c->g = g;
}

/* ---- UREI 1176LN ------------------------------------------------------------- *
 * Peak limiter with a FET as the shunt leg, controlled from its own output.
 * Attack 20..800 us and release 50 ms..1.1 s on the original [PUB]; fixed here.    */
#define U_THR  0.20f           /* [EST] */
#define U_C    9.0f            /* [EST] fitted to 4:1, see test.py */
#define U_ATT  0.0003f         /* inside the published range       */
#define U_REL  0.15f           /* inside the published range       */
static float fet_out(float x) {                 /* static curve: y (1 + (C (y - T))^2) = x */
    float lo = 0.0f, hi = x;
    for (int i = 0; i < 24; i++) {
        const float y = 0.5f * (lo + hi), e = y > U_THR ? U_C * (y - U_THR) : 0.0f;
        if (y * (1.0f + e * e) < x) lo = y; else hi = y;
    }
    return lo;
}
static void fet(cl_comp *c, const float *in, float *out, int n) {
    const float ka = 1.0f / (U_ATT * CL_FS), kr = 1.0f / (U_REL * CL_FS);
    float cv = c->cv;
    for (int i = 0; i < n; i++) {
        const float y = in[i] * c->drive / (1.0f + cv * cv), a = fabsf(y) - U_THR;
        const float t = a > 0.0f ? U_C * a : 0.0f;
        cv += (t > cv ? ka : kr) * (t - cv);
        out[i] = y * c->makeup;
    }
    c->cv = cv;
}

static void derive(cl_comp *c) {
    const float a = c->amt, refDb = 20.0f * log10f(REF);
    c->rs = 500e3f * (1.0f - a) * (1.0f - a);                     /* pot taper [EST] */
    if (c->cur == CL_DBX160) {
        c->thr = -8.0f - 34.0f * a;                               /* -40..+20 dBu on the original [PUB] */
        c->makeup = cl_db(-dbx_gr(refDb, c->thr));
    } else if (c->cur == CL_1176) {
        c->drive = cl_db(30.0f * a);
        c->makeup = REF / fet_out(REF * c->drive);
    }
    c->amtDone = a; c->curDone = c->cur;
}
static void reset(cl_comp *c) {
    c->z1 = c->z2 = c->vo = c->hp = c->w[0] = c->w[1] = 0.0f;
    c->vc = 3.0f; c->ms = 0.0f; c->g = c->makeup; c->cv = 0.0f;
}
void cl_comp_init(cl_comp *c) {
    memset(c, 0, sizeof *c);
    c->level = c->lvl = 1.0f; c->amount = c->amt = 0.5f;
    dyna_init(c); derive(c); reset(c);
}
void cl_comp_run(cl_comp *c, const float *in, float *out, int n) {
    const bool want = c->on && c->type == c->cur;
    if (!want && c->fade <= 0.0f) {
        if (c->type != c->cur) { c->cur = c->type; derive(c); }
        reset(c);
        memcpy(out, in, (size_t)n * sizeof(float));
        return;
    }
    c->amt += 0.02f * (c->amount - c->amt);
    if (fabsf(c->amt - c->amount) < 1e-3f) c->amt = c->amount;
    if (c->amt != c->amtDone || c->cur != c->curDone) derive(c);

    float y[16];
    switch (c->cur) {
    case CL_DYNACOMP: dyna(c, in, y, n); break;
    case CL_DBX160:   dbx(c, in, y, n); break;
    default:          fet(c, in, y, n); break;
    }
    for (int i = 0; i < n; i++) {
        c->lvl += 0.002f * (c->level - c->lvl);
        c->fade = want ? cl_min(c->fade + FADE, 1.0f) : cl_max(c->fade - FADE, 0.0f);
        /* output stage: straight to 0.7, then bends towards 1.1 on pick attacks */
        float v = y[i] * c->lvl;
        const float a = fabsf(v) - 0.7f;
        if (a > 0.0f) v = copysignf(0.7f + 0.4f * a / (0.4f + a), v);
        out[i] = in[i] + c->fade * (v - in[i]);
    }
}
