#include "clean_factory.h"
#include "cl_util.h"
#include <string.h>

#define B      16                      /* block; the echo and reverb see B/2 samples */
#define UNITY  0.505f                  /* converter gain, as in chorus_factory.c     */

const cl_range CL_RANGE[P_COUNT] = {
    [P_CMP_ON] = { 0, 1, 1 }, [P_CMP_TYPE] = { 0, CL_COMPS - 1, 1 }, [P_CMP_AMT] = { 0, 200, 4 }, [P_CMP_LVL] = { 0, 200, 4 },
    [P_CHO_ON] = { 0, 1, 1 }, [P_CHO_TYPE] = { 0, CL_CHORUSES - 1, 1 }, [P_CHO_RATE] = { 0, 200, 4 }, [P_CHO_DEPTH] = { 0, 200, 4 }, [P_CHO_MIX] = { 0, 200, 4 },
    [P_DLY_ON] = { 0, 1, 1 }, [P_DLY_TYPE] = { 0, CL_ECHOES - 1, 1 }, [P_DLY_MS] = { 20, 1190, 5 }, [P_DLY_NOTE] = { 0, 2, 1 },
    [P_DLY_FB] = { 0, 200, 4 }, [P_DLY_MOD] = { 0, 200, 4 }, [P_DLY_MIX] = { 0, 200, 4 },
    [P_REV_ON] = { 0, 1, 1 }, [P_REV_TYPE] = { 0, CL_VERBS - 1, 1 }, [P_REV_DECAY] = { 2, 99, 1 }, [P_REV_TONE] = { 0, 200, 4 },
    [P_REV_PRE] = { 0, 100, 5 }, [P_REV_MIX] = { 0, 200, 4 },
};
const cl_chorus CL_CHORUS[CL_CHORUSES] = {
    { "CE-2", CF_CE2, 0 }, { "JC-120", CF_JC120, 0 }, { "DIM-D 1", CF_DIMD, 0 }, { "DIM-D 2", CF_DIMD, 1 },
    { "DIM-D 3", CF_DIMD, 2 }, { "DIM-D 4", CF_DIMD, 3 }, { "TRISTEREO", CF_TRISTEREO, 0 }, { "TC SCF", CF_SCF, 0 },
};
const char *const CL_COMP_NAME[CL_COMPS] = { "DYNACOMP", "DBX 160X", "1176LN" };
const char *const CL_ECHO_NAME[CL_ECHOES] = { "DD-2", "SDE-3000", "DM-2", "PINGPONG", "DUAL 3:4" };
const char *const CL_VERB_NAME[CL_VERBS] = { "PLATE", "HALL", "ROOM", "NONLIN" };

/*                       comp: on type amt lvl   chorus: on type rate dep mix   delay: on type ms note fb mod mix     reverb: on type dec tone pre mix */
const cl_preset CL_PRESET[CL_PRESETS] = {
    { "GLASS",      { 1, CL_DYNACOMP, 110,  72,  1, 0,  80, 110, 100,  1, CL_DD2,      380, 0,  50,  0, 36,  1, CL_PLATE,  18, 130, 20,  50 } },
    { "LA SESSION", { 1, CL_DBX160,   120,  52,  1, 6, 100, 100, 100,  1, CL_DUAL,     480, 0,  60, 40, 50,  1, CL_HALL,   24, 130, 30,  50 } },
    { "DOTTED 8TH", { 1, CL_1176,      90,  96,  0, 0, 100, 100, 100,  1, CL_SDE3000,  375, 1,  76, 50, 90,  1, CL_HALL,   20, 110, 20,  36 } },
    { "JAZZ COMBO", { 0, CL_DBX160,    60, 100,  1, 1, 100, 100, 100,  0, CL_DD2,      300, 0,  40,  0, 30,  1, CL_ROOM,    8, 110,  5,  50 } },
    { "FUNK SNAP",  { 1, CL_DYNACOMP, 150,  76,  1, 2, 100, 100, 100,  0, CL_DD2,      120, 2,  20,  0, 30,  1, CL_ROOM,    5, 140,  0,  36 } },
    { "DREAM HALL", { 1, CL_DBX160,   100,  60,  1, 5, 100, 100, 110,  1, CL_PINGPONG, 430, 0,  90, 60, 60,  1, CL_HALL,   42, 110, 40,  84 } },
    { "GATED",      { 1, CL_1176,     110,  88,  1, 2, 100, 100, 100,  0, CL_DD2,      250, 0,  40,  0, 30,  1, CL_NONLIN, 24, 140,  0,  76 } },
    { "SLAP DM",    { 1, CL_DYNACOMP,  90,  84,  0, 0,  80, 100, 100,  1, CL_DM2,      130, 2,  40, 30, 70,  1, CL_PLATE,  12, 110,  0,  36 } },
};

float CL_ToneHz(int k) { return 1000.0f * powf(10.0f, (float)k / 200.0f); }          /* 1 .. 10 kHz */
static float mixGain(int k) { const float m = (float)k / 200.0f; return 1.2f * m * (0.4f + 0.6f * m); }

void CL_Set(CleanFactory *c, int id, int v) {
    if (id < 0 || id >= P_COUNT) return;
    const cl_range *r = &CL_RANGE[id];
    v = v < r->min ? r->min : v > r->max ? r->max : v;
    c->p[id] = (uint16_t)v;
    c->shed = false;
    const float k = (float)v / 200.0f;
    switch (id) {
    case P_CMP_ON:    c->comp.on = v; break;
    case P_CMP_TYPE:  c->comp.type = (uint8_t)v; break;
    case P_CMP_AMT:   c->comp.amount = k; break;
    case P_CMP_LVL:   c->comp.level = cl_db(24.0f * k - 12.0f); break;
    case P_CHO_ON:    CF_SetBypass(&c->cho, c->bypass || !v); break;
    case P_CHO_TYPE:  CF_Select(&c->cho, CL_CHORUS[v].unit, CL_CHORUS[v].mode);
                      for (int i = 0; i < 3; i++) CF_SetKnob(&c->cho, i, (float)c->p[P_CHO_RATE + i] / 200.0f);
                      break;
    case P_CHO_RATE: case P_CHO_DEPTH: case P_CHO_MIX: CF_SetKnob(&c->cho, id - P_CHO_RATE, k); break;
    case P_DLY_ON:    c->dlyOn = v; break;
    case P_DLY_TYPE:  c->echo->type = (uint8_t)v; break;
    case P_DLY_MS:    c->echo->ms = (float)v; break;
    case P_DLY_FB:    c->echo->fb = 0.95f * k; break;
    case P_DLY_MOD:   c->echo->mod = k; break;
    case P_DLY_MIX:   c->dlyMix = mixGain(v); break;
    case P_REV_ON:    c->revOn = v; break;
    case P_REV_TYPE:  c->verb->type = (uint8_t)v; break;
    case P_REV_DECAY: c->verb->seconds = 0.1f * (float)v; break;
    case P_REV_TONE:  c->verb->toneHz = CL_ToneHz(v); break;
    case P_REV_PRE:   c->verb->preMs = (float)v; break;
    case P_REV_MIX:   c->revMix = mixGain(v); break;
    default: break;                    /* P_DLY_NOTE only matters to the tap button */
    }
}
void CL_Load(CleanFactory *c, const uint16_t p[P_COUNT]) { for (int i = 0; i < P_COUNT; i++) CL_Set(c, i, p[i]); }
void CL_SetLevelDb(CleanFactory *c, float dB) { c->level = cl_db(cl_clamp(dB, -40.0f, 6.0f)); }
void CL_SetMono(CleanFactory *c, bool on) { c->mono = on; }
void CL_SetBypass(CleanFactory *c, bool on) {
    c->bypass = on;
    CF_SetBypass(&c->cho, on || !c->p[P_CHO_ON]);
    c->comp.on = !on && c->p[P_CMP_ON];
}
void CL_Service(CleanFactory *c) { CF_Service(&c->cho); }
void CL_ReportLoad(CleanFactory *c, float load) {
    c->hot = load > 0.97f ? (uint8_t)(c->hot + 1) : 0;
    if (c->hot >= 10) { c->hot = 0; c->shed = true; }
}

void CL_Init(CleanFactory *c, cl_echo *echo, cl_verb *verb) {
    memset(c, 0, sizeof *c);
    c->echo = echo; c->verb = verb;
    CF_Init(&c->cho);
    cl_comp_init(&c->comp); cl_echo_init(echo); cl_verb_init(verb);
    for (int i = 0; i < 3; i++) bf_halfband_init(&c->hb[i], 0);
    c->level = c->lvl = 1.0f; c->feed = 1.0f;
    CL_Load(c, CL_PRESET[0].p);
}

/* ---- audio ------------------------------------------------------------------- */
static inline float limit(float x) {                   /* straight to 0.7, then bends towards 1 */
    const float a = fabsf(x);
    if (a <= 0.7f) return x;
    const float u = (a - 0.7f) * (1.0f / 0.3f), y = 0.7f + 0.3f * u / (1.0f + u);
    return x < 0.0f ? -y : y;
}

static void block(CleanFactory *c, const float *in, float *left, float *right) {
    float x[B], L[B], R[B], s[B / 2], el[B / 2], er[B / 2], rl[B / 2], rr[B / 2];
    const float sm = 0.0165f;                          /* ~20 ms per block of 16 */

    cl_comp_run(&c->comp, in, x, B);

    /* chorus; its mono fold-down feeds the time effects, because on several of
     * these units left + right cancels the chorus */
    const float ms = c->cho.cfg[c->cho.active].m->monoSum, f0 = c->cho.fade;
    CF_Process(&c->cho, x, L, R, B);
    const float f1 = c->cho.fade, df = (f1 - f0) * (1.0f / B);

    const float lvl0 = c->lvl; c->lvl += sm * (c->level - c->lvl);
    const float dl = (c->lvl - lvl0) * (1.0f / B);
    const float feed0 = c->feed; c->feed += 2.0f * sm * ((c->bypass ? 0.0f : 1.0f) - c->feed);
    const float mm = c->monoMix + sm * ((c->mono ? 1.0f : 0.0f) - c->monoMix);
    c->monoMix = mm < 1e-3f ? 0.0f : mm > 0.999f ? 1.0f : mm;

    float send[B];
    for (int i = 0; i < B; i++) {
        /* ms (L + R) counts the clean part twice while the chorus is faded out */
        const float m = ms > 0.0f ? ms * (L[i] + R[i]) + (1.0f - 2.0f * ms) * (1.0f - (f0 + df * (float)i)) * x[i] * UNITY : L[i];
        send[i] = m;
        L[i] += c->monoMix * (m - L[i]);
        R[i] += c->monoMix * (m - R[i]);
    }
    for (int i = 0; i < B / 2; i++) s[i] = (feed0 + (c->feed - feed0) * (float)i * (2.0f / B)) * bf_hb_down(&c->hb[0], &send[2 * i]);

    const float dm0 = c->dm, rm0 = c->rm;
    const bool revOn = c->revOn && !c->shed;
    c->dm += sm * ((c->dlyOn ? c->dlyMix : 0.0f) - dm0);
    c->rm += sm * ((revOn ? c->revMix : 0.0f) - rm0);
    if (!c->dlyOn && c->dm < 1e-4f) { c->dm = 0.0f; c->echoIdle = true; }
    if (!revOn && c->rm < 1e-4f) { c->rm = 0.0f; c->verbIdle = true; }
    const float hdm = (c->dm - dm0) * (2.0f / B), hrm = (c->rm - rm0) * (2.0f / B);

    if (c->dlyOn || !c->echoIdle) {
        if (c->echoIdle) { cl_echo_clear(c->echo); c->echo->cur = c->echo->type; c->echoIdle = false; }
        cl_echo_run(c->echo, s, el, er, B / 2);
        for (int i = 0; i < B / 2; i++) {
            const float g = dm0 + hdm * (float)i;
            el[i] *= g; er[i] *= g;
        }
    } else { memset(el, 0, sizeof el); memset(er, 0, sizeof er); }

    if (revOn || !c->verbIdle) {
        if (c->verbIdle) { c->verb->cur = c->verb->type; cl_verb_clear(c->verb); c->verbIdle = false; }
        for (int i = 0; i < B / 2; i++) s[i] += 0.5f * (el[i] + er[i]);
        cl_verb_run(c->verb, s, rl, rr);
        for (int i = 0; i < B / 2; i++) {
            const float g = rm0 + hrm * (float)i;
            el[i] += g * rl[i]; er[i] += g * rr[i];
        }
    }

    for (int i = 0; i < B / 2; i++) {
        float a[2], b[2];
        bf_hb_up(&c->hb[1], el[i], a); bf_hb_up(&c->hb[2], er[i], b);
        for (int k = 0; k < 2; k++) {
            const float g = lvl0 + dl * (float)(2 * i + k), m = 0.5f * (a[k] + b[k]) * c->monoMix, n = 1.0f - c->monoMix;
            left[2 * i + k]  = limit(g * (L[2 * i + k] + n * a[k] + m));
            right[2 * i + k] = limit(g * (R[2 * i + k] + n * b[k] + m));
        }
    }
}
void CL_Process(CleanFactory *c, const float *in, float *l, float *r, int n) {
    for (int i = 0; i + B <= n; i += B) block(c, in + i, l + i, r + i);
}
