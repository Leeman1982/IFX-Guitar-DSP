#include "uf_util.h"
#include "ultimate.h"
#include <string.h>

#define FB     64                      /* block; the echo and reverb see FB/2 samples */
#define HB     (FB / 2)
#define UNITY  0.505f                  /* PCM1808 full scale 3 Vpp, PCM5102 5.94 Vpp */
#define STEP(ms) ((float)FB / (0.001f * (ms) * CL_FS))    /* per block, for a fade of so many ms */

_Static_assert(sizeof(UltimateFactory) <= 32768, "keep the engine inside its share of CCM");
_Static_assert(sizeof(uf_echo) + sizeof(uf_verb) <= 107 * 1024, "keep the long lines inside their share of SRAM");

const uf_range UF_RANGE[P_COUNT] = {
#define ONOFF { 0, 1, 1 }
#define KNOB  { 0, 200, 4 }
    [P_GATE_ON] = ONOFF, [P_GATE_THR] = KNOB, [P_GATE_REL] = KNOB,
    [P_CMP_ON] = ONOFF, [P_CMP_TYPE] = { 0, UF_COMPS - 1, 1 }, [P_CMP_AMT] = KNOB, [P_CMP_LVL] = KNOB,
    [P_DRV_ON] = ONOFF, [P_DRV_TYPE] = { 0, UF_DRIVES - 1, 1 }, [P_DRV_GAIN] = KNOB, [P_DRV_TONE] = KNOB, [P_DRV_LVL] = KNOB,
    [P_AMP_ON] = ONOFF, [P_AMP_TYPE] = { 0, UF_AMPS - 1, 1 }, [P_GAIN] = KNOB, [P_BASS] = KNOB, [P_MID] = KNOB, [P_TREBLE] = KNOB,
    [P_PRESENCE] = KNOB, [P_MASTER] = KNOB, [P_AMP_LVL] = KNOB,
    [P_CAB_ON] = ONOFF, [P_CAB_TYPE] = { 0, UF_CABS + UF_USER_CABS - 1, 1 }, [P_CAB_LOCUT] = KNOB, [P_CAB_HICUT] = KNOB,
    [P_MOD_ON] = ONOFF, [P_MOD_TYPE] = { 0, UF_MODS - 1, 1 }, [P_MOD_RATE] = KNOB, [P_MOD_DEPTH] = KNOB, [P_MOD_MIX] = KNOB,
    [P_DLY_ON] = ONOFF, [P_DLY_TYPE] = { 0, UF_ECHOES - 1, 1 }, [P_DLY_MS] = { 20, 1190, 5 }, [P_DLY_NOTE] = { 0, 2, 1 },
    [P_DLY_FB] = KNOB, [P_DLY_MOD] = KNOB, [P_DLY_MIX] = KNOB,
    [P_REV_ON] = ONOFF, [P_REV_TYPE] = { 0, UF_VERBS - 1, 1 }, [P_REV_DECAY] = { 2, 99, 1 }, [P_REV_TONE] = KNOB,
    [P_REV_PRE] = { 0, 100, 5 }, [P_REV_MIX] = KNOB,
};
_Static_assert(UF_MODS == (int)UF_MOD_COUNT && UF_ECHOES == (int)UF_ECHO_COUNT && UF_VERBS == (int)UF_VERB_COUNT && UF_COMPS == (int)CL_COMPS, "type counts");

/* ---- names and units ---------------------------------------------------------- */
static const char *pick(const char *const *t, int i, int n) { return i >= 0 && i < n ? t[i] : "-"; }
static const char *const COMP_NAME[UF_COMPS] = { "DYNACOMP", "DBX 160X", "1176LN" };
const char *UF_CompName(int i)  { return pick(COMP_NAME, i, UF_COMPS); }
const char *UF_DriveName(int i) { return pick(UF_DRIVE_NAME, i, UF_DRIVES); }
const char *UF_AmpName(int i)   { return pick(UF_AMP_NAME, i, UF_AMPS); }
const char *UF_ModName(int i)   { return pick(UF_MOD_NAME, i, UF_MODS); }
const char *UF_EchoName(int i)  { return pick(UF_ECHO_NAME, i, UF_ECHOES); }
const char *UF_VerbName(int i)  { return pick(UF_VERB_NAME, i, UF_VERBS); }
const char *UF_CabName(int i) {
    if (i < UF_CABS) return pick(UF_CAB_NAME, i, UF_CABS);
    const char *s = i < UF_CABS + UF_USER_CABS ? uf_cab_user_name(i - UF_CABS) : 0;
    return s ? s : "EMPTY";
}
int UF_CabCount(void) {
    int n = 0;
    while (n < UF_USER_CABS && uf_cab_user_name(n)) n++;
    return UF_CABS + n;
}
float UF_GateDb(int k) { return -80.0f + 0.25f * (float)k; }                         /* -80 .. -30 dB */
float UF_ToneHz(int k) { return 1000.0f * expf(0.0115129255f * (float)k); }          /* 1 .. 10 kHz */
float UF_CutHz(int param, int k) {
    if (param == P_CAB_LOCUT) return k <= 0 ? 0.0f : 20.0f * expf(0.0134f * (float)k);          /* off, 21 .. 292 Hz */
    return k >= 200 ? 0.0f : 2000.0f * expf(0.0104f * (float)k);                                /* 2 .. 16 kHz, 10 = off */
}
float UF_ModRateHz(int t, int k) { return t >= 0 && t < UF_MODS ? uf_mod_hz(t, (float)k / 200.0f) : 0.0f; }
float UF_EchoMaxMs(int t) { return uf_echo_max_ms(t); }
void  UF_ModStock(int t, uint16_t k[3]) { uf_mod_stock(t >= 0 && t < UF_MODS ? t : 0, k); }
static float mixGain(int k) { const float m = (float)k / 200.0f; return 1.2f * m * (0.4f + 0.6f * m); }

/* ---- main loop ------------------------------------------------------------------- *
 * UF_Set only notes the value.  UF_Service hands it over: single words straight to the audio side, the
 * guitar side through its own *_set functions, which swap whole settings.  A preset change is
 * applied while the audio side keeps the signal muted, so nobody hears half of it. */
enum { S_GATE = 1, S_CMP = 2, S_DRV = 4, S_AMP = 8, S_CAB = 16, S_MOD = 32, S_DLY = 64, S_REV = 128, S_ALL = 255 };
static uint16_t section(int p) {
    return p <= P_GATE_REL ? S_GATE : p <= P_CMP_LVL ? S_CMP : p <= P_DRV_LVL ? S_DRV : p <= P_AMP_LVL ? S_AMP : p <= P_CAB_HICUT ? S_CAB
         : p <= P_MOD_MIX ? S_MOD : p <= P_DLY_MIX ? S_DLY : S_REV;
}
static float knob(const UltimateFactory *f, int p) { return (float)f->p[p] * (1.0f / 200.0f); }
static void apply(UltimateFactory *f, uint16_t d) {
    const uint16_t *p = f->p;
    if (d & S_GATE) uf_gate_set(&f->gate, p[P_GATE_ON], UF_GateDb(p[P_GATE_THR]), knob(f, P_GATE_REL));
    if (d & S_CMP) {
        f->comp.type = (uint8_t)p[P_CMP_TYPE]; f->comp.amount = knob(f, P_CMP_AMT);
        f->comp.level = cl_db(24.0f * knob(f, P_CMP_LVL) - 12.0f); f->comp.on = p[P_CMP_ON];
    }
    if (d & S_DRV) uf_drive_set(&f->drive, p[P_DRV_ON], p[P_DRV_TYPE], knob(f, P_DRV_GAIN), knob(f, P_DRV_TONE), knob(f, P_DRV_LVL));
    if (d & S_AMP) {
        const uf_amp_knobs k = { knob(f, P_GAIN), knob(f, P_BASS), knob(f, P_MID), knob(f, P_TREBLE), knob(f, P_PRESENCE), knob(f, P_MASTER), knob(f, P_AMP_LVL) };
        uf_amp_set(&f->amp, p[P_AMP_ON], p[P_AMP_TYPE], &k);
    }
    if (d & S_CAB) uf_cab_set(f->cab, p[P_CAB_ON], p[P_CAB_TYPE], UF_CutHz(P_CAB_LOCUT, p[P_CAB_LOCUT]), UF_CutHz(P_CAB_HICUT, p[P_CAB_HICUT]));
    if (d & S_MOD) {
        for (int i = 0; i < 3; i++) f->mod.knob[i] = knob(f, P_MOD_RATE + i);
        f->mod.type = (uint8_t)p[P_MOD_TYPE]; f->mod.on = p[P_MOD_ON] && f->shed < 2;
    }
    if (d & S_DLY) {
        f->echo->type = (uint8_t)p[P_DLY_TYPE]; f->echo->ms = (float)p[P_DLY_MS];
        f->echo->fb = 0.95f * knob(f, P_DLY_FB); f->echo->mod = knob(f, P_DLY_MOD);
        f->dlyMix = mixGain(p[P_DLY_MIX]); f->dlyOn = p[P_DLY_ON];
    }
    if (d & S_REV) {
        f->verb->type = (uint8_t)p[P_REV_TYPE]; f->verb->seconds = 0.1f * (float)p[P_REV_DECAY];
        f->verb->toneHz = UF_ToneHz(p[P_REV_TONE]); f->verb->preMs = (float)p[P_REV_PRE];
        f->revMix = mixGain(p[P_REV_MIX]); f->revOn = p[P_REV_ON];
    }
}
static uint16_t clampPar(int id, int v) {
    const uf_range *r = &UF_RANGE[id];
    return (uint16_t)(v < r->min ? r->min : v > r->max ? r->max : v);
}
void UF_Set(UltimateFactory *f, int id, int v) {
    if (id < 0 || id >= P_COUNT) return;
    f->p[id] = clampPar(id, v);
    f->dirty |= section(id);
    if (f->shed) { f->shed = 0; f->dirty |= S_MOD; }
}
void UF_Load(UltimateFactory *f, const uint16_t p[P_COUNT]) {
    for (int i = 0; i < P_COUNT; i++) f->p[i] = clampPar(i, p[i]);
    f->shed = 0;
    f->loading = true;                                 /* the audio side fades out and raises `ducked` */
}
void UF_Service(UltimateFactory *f) {
    if (f->sick) {                                     /* the guitar side blew up: start it again, the interrupt leaves it alone */
        uf_gate_init(&f->gate); uf_drive_init(&f->drive); uf_amp_init(&f->amp); uf_cab_init(f->cab);
        apply(f, S_GATE | S_DRV | S_AMP | S_CAB);
        __asm volatile("" ::: "memory");
        f->sick = false;
    }
    f->tunerHz = f->tuning ? uf_tuner_hz(&f->tuner) : 0.0f;        /* a short slice of the search per call */
    if (f->loading) {
        if (!f->ducked) return;
        /* echoes of another delay or another time would bend in pitch: begin empty */
        if (f->dlyOn && f->p[P_DLY_ON] && (f->echo->ms != (float)f->p[P_DLY_MS] || f->echo->type != f->p[P_DLY_TYPE])) f->echo->restart = true;
        f->dirty = 0;
        apply(f, S_ALL);
        __asm volatile("" ::: "memory");
        f->loading = false;
    } else if (f->dirty) { const uint16_t d = f->dirty; f->dirty = 0; apply(f, d); }
}
void UF_SetLevelDb(UltimateFactory *f, float dB) { f->level = cl_db(cl_clamp(dB, -40.0f, 6.0f)); }
void UF_SetInputDb(UltimateFactory *f, float dB) { f->trim = cl_db(cl_clamp(dB, -12.0f, 12.0f)); }
void UF_SetOut(UltimateFactory *f, int mode) { if (mode >= 0 && mode < UF_OUTS) f->out = (uint8_t)mode; }
void UF_SetBypass(UltimateFactory *f, bool on) { f->bypass = on; }
void UF_SetFreeze(UltimateFactory *f, bool on) {
    if (!on) { f->frozen = 0; f->verb->freeze = false; f->echo->freeze = false; }
    else if (!f->frozen) {
        if (f->revOn && !f->shed) { f->verb->freeze = true; f->frozen = 1; }
        else if (f->dlyOn) { f->echo->freeze = true; f->frozen = 2; }
    }
}
void UF_ReportLoad(UltimateFactory *f, float load) {
    /* after dropping something: 20 blocks for it to fade before judging again */
    if (f->hot < 0) f->hot++;
    else if (load <= 0.97f) f->hot = 0;
    else if (++f->hot >= 10) {
        f->hot = -20;
        if (f->shed == 0 && (f->revOn || f->frozen == 1)) f->shed = 1;
        else { f->shed = 2; f->mod.on = false; }
    }
}
int   UF_Shed(const UltimateFactory *f) { return f->shed; }
float UF_InputPeak(UltimateFactory *f) { const float p = f->peak; f->peak = 0.0f; return cl_min(p, 1.0f); }
void  UF_SetTuner(UltimateFactory *f, bool on) { f->tunerOn = on; }
float UF_TunerHz(UltimateFactory *f) { return f->tunerOn ? f->tunerHz : 0.0f; }

void UF_Init(UltimateFactory *f, uf_echo *echo, uf_verb *verb, uf_cab *cab) {
    memset(f, 0, sizeof *f);
    f->echo = echo; f->verb = verb; f->cab = cab;
    uf_gate_init(&f->gate); cl_comp_init(&f->comp); uf_drive_init(&f->drive); uf_amp_init(&f->amp); uf_tuner_init(&f->tuner);
    uf_cab_init(cab); uf_mod_init(&f->mod); uf_echo_init(echo); uf_verb_init(verb);
    f->level = f->lvl = f->trim = f->trm = 1.0f; f->fx = f->duck = f->mute = 1.0f;
    f->echoIdle = f->verbIdle = true;
    for (int i = 0; i < P_COUNT; i++) f->p[i] = clampPar(i, UF_PRESET[0].p[i]);
    apply(f, S_ALL);
}

/* ---- half-band filters ----------------------------------------------------------- *
 * bf_hb_down and bf_hb_up of ifx_bf_math.h for whole blocks, with the state in registers. */
#define C0 0.0610594761f
#define C1 0.2209691851f
#define C2 0.4303240313f
#define C3 0.6508354670f
#define C4 0.8765982613f
#define AP(c, k, in, o) const float o = (c) * ((in) - y##k) + x##k; x##k = (in); y##k = o
#define HB_IN  float x0 = h->x[0], x1 = h->x[1], x2 = h->x[2], x3 = h->x[3], x4 = h->x[4], y0 = h->y[0], y1 = h->y[1], y2 = h->y[2], y3 = h->y[3], y4 = h->y[4]
#define HB_OUT h->x[0] = x0; h->x[1] = x1; h->x[2] = x2; h->x[3] = x3; h->x[4] = x4; h->y[0] = y0; h->y[1] = y1; h->y[2] = y2; h->y[3] = y3; h->y[4] = y4
static void down(uf_hband *h, const float *in, float *out) {
    HB_IN;
    for (int i = 0; i < HB; i++) {
        const float a = in[2 * i + 1], b = in[2 * i];
        AP(C0, 0, a, p); AP(C2, 2, p, q); AP(C4, 4, q, r);
        AP(C1, 1, b, s); AP(C3, 3, s, t);
        out[i] = 0.5f * (r + t);
    }
    HB_OUT;
}
static void up(uf_hband *h, const float *in, float *out) {
    HB_IN;
    for (int i = 0; i < HB; i++) {
        const float a = in[i];
        AP(C0, 0, a, p); AP(C2, 2, p, q); AP(C4, 4, q, r);
        AP(C1, 1, a, s); AP(C3, 3, s, t);
        out[2 * i] = r; out[2 * i + 1] = t;
    }
    HB_OUT;
}

/* ---- audio --------------------------------------------------------------------------- */
static inline float limit(float x) {                   /* straight to 0.7, then bends towards 1 */
    const float a = fabsf(x);
    if (a <= 0.7f) return x;
    const float u = (a - 0.7f) * (1.0f / 0.3f), y = 0.7f + 0.3f * u / (1.0f + u);
    return x < 0.0f ? -y : y;
}
static float glide(float *x, float goal) {             /* ~20 ms; returns the step per sample */
    const float a = *x, e = goal - a;
    *x = fabsf(e) < 1e-4f ? goal : a + 0.0645f * e;
    return (*x - a) * (1.0f / FB);
}
/* A level between 0 and 1 that must reach its ends: linear */
static float fade(float *x, bool on, float step) { const float a = *x; *x = uf_ramp(a, on ? 1.0f : 0.0f, step); return (*x - a) * (1.0f / FB); }
static bool bad(const float *x, int n) { float s = 0.0f; for (int i = 0; i < n; i++) s += x[i] * 0.0f; return !(s == 0.0f); }

static void block(UltimateFactory *f, const float *in, float *left, float *right) {
    float raw[FB], x[FB], L[FB], R[FB], send[FB], s[HB], el[HB], er[HB], wl[FB], wr[FB];

    /* input: trim, level meter; a broken sample becomes silence */
    float pk = 0.0f;
    for (int i = 0; i < FB; i++) { const float v = in[i], a = fabsf(v); raw[i] = a < 2.0f ? v : 0.0f; if (a < 2.0f && a > pk) pk = a; }
    { float g = f->trm; const float d = glide(&f->trm, f->trim); for (int i = 0; i < FB; i++) { g += d; x[i] = g * raw[i]; } }
    const float meter = pk >= 0.99f ? 1.0f : cl_min(pk * f->trm, 1.0f);      /* 1 also when the converter itself clips */
    if (meter > f->peak) f->peak = meter;

    /* tuner and output switch: fade out, change, let old sound run out of the lines, fade in */
    const bool quiet = f->tunerOn || f->out != f->outNow;
    const float mute0 = f->mute, dmute = fade(&f->mute, !quiet && !f->hold, STEP(6.0f));
    if (f->hold) f->hold--;
    if (quiet && mute0 <= 0.0f) { f->outNow = f->out; f->hold = 20; }
    if (f->tunerOn) {
        if (!f->tuning) { uf_tuner_init(&f->tuner); f->tuning = true; }
        uf_tuner_feed(&f->tuner, x, FB);
        if (mute0 <= 0.0f) {
            if (!f->frozen) { f->echo->restart = f->verb->restart = true; }
            memset(left, 0, FB * sizeof *left); memset(right, 0, FB * sizeof *right);
            return;
        }
    } else f->tuning = false;

    /* guitar side; buffers change roles, nothing is copied */
    const int mode = f->outNow;
    float g1[FB], *y = x;
    if (f->sick) memset(x, 0, sizeof x);
    else {
        for (int i = 0; i < FB; i += 16) cl_comp_run(&f->comp, x + i, g1 + i, 16);
        uf_drive_run(&f->drive, g1, FB);
        uf_gate_run(&f->gate, x, g1, FB);               /* listens to the clean input */
        uf_amp_run(&f->amp, g1, FB);
        if (mode < UF_OUT_SPLIT) uf_cab_run(f->cab, g1, x, FB); else y = g1;
        if (bad(y, FB)) { memset(y, 0, sizeof x); f->sick = true; }
    }
    /* preset change: fade out, wait for the main loop, leave the guitar side 12 ms to settle, fade in */
    float g = f->duck; const float dg = fade(&f->duck, !f->loading && !f->duckHold, STEP(6.0f));
    if (f->loading) { if (f->duck <= 0.0f) { f->duckHold = 9; f->ducked = true; } }
    else { f->ducked = false; if (f->duckHold) f->duckHold--; }
    for (int i = 0; i < FB; i++) { g += dg; y[i] *= UNITY * g; }

    uf_mod_run(&f->mod, y, L, R, send, FB);

    const bool mono = mode == UF_OUT_MONO || mode == UF_OUT_SPLIT;
    /* bypass: effects fade out, the input fades in, the time effects get nothing more but ring out */
    float fx = f->fx; const float dfx = fade(&f->fx, !f->bypass, STEP(8.0f));
    {
        float a = fx, y[FB];
        for (int i = 0; i < FB; i++) { a += dfx; y[i] = a * send[i]; }
        down(&f->hb[0], y, s);
    }

    /* delay and reverb: kept running until their level is down, started empty */
    const bool dlyOn = f->dlyOn || f->frozen == 2, revOn = (f->revOn || f->frozen == 1) && !f->shed;
    float dm = f->dm, rm = f->rm;
    const float ddm = 2.0f * glide(&f->dm, dlyOn ? f->dlyMix : 0.0f);
    const float drm = f->shed ? 2.0f * (uf_ramp(rm, 0.0f, STEP(6.0f)) - rm) * (1.0f / FB) : 2.0f * glide(&f->rm, revOn ? f->revMix : 0.0f);
    if (f->shed) f->rm = rm + drm * (float)HB;
    const bool echoRuns = dlyOn || dm > 0.0f, verbRuns = revOn || rm > 0.0f;
    if (echoRuns) {
        if (f->echoIdle) { f->echo->mute = 0.0f; f->echo->restart = true; f->echoIdle = false; }
        uf_echo_run(f->echo, s, el, er, HB);
        for (int i = 0; i < HB; i++) { dm += ddm; el[i] *= dm; er[i] *= dm; }
    } else { f->echoIdle = true; memset(el, 0, sizeof el); memset(er, 0, sizeof er); }
    if (verbRuns) {
        if (f->verbIdle) { f->verb->mute = 0.0f; f->verb->restart = true; f->verbIdle = false; }
        float rl[HB], rr[HB];
        if (echoRuns) for (int i = 0; i < HB; i++) s[i] += 0.5f * (el[i] + er[i]);
        for (int i = 0; i < HB; i += 8) uf_verb_run(f->verb, s + i, rl + i, rr + i);
        for (int i = 0; i < HB; i++) { rm += drm; el[i] += rm * rl[i]; er[i] += rm * rr[i]; }
    } else f->verbIdle = true;

    /* output.  One amplifier: a single mono sum, in which the modulation does not cancel. */
    float lv = f->lvl, mu = mute0, a = fx;
    const float dlv = glide(&f->lvl, f->level);
    if (mono) {
        if (echoRuns || verbRuns) { for (int i = 0; i < HB; i++) el[i] = 0.5f * (el[i] + er[i]); up(&f->hb[1], el, wl); } else memset(wl, 0, sizeof wl);
        for (int i = 0; i < FB; i++) { a += dfx; wl[i] += a * send[i]; }
        float *dry = wl, *cab = wr;
        /* two outputs at once: the whole mono signal once through the cabinet and once past it */
        if (mode == UF_OUT_SPLIT && !f->sick) { uf_cab_run(f->cab, dry, cab, FB); if (bad(cab, FB)) { memset(cab, 0, sizeof wr); f->sick = true; } }
        else cab = dry;
        a = fx;
        for (int i = 0; i < FB; i++) {
            lv += dlv; mu += dmute; a += dfx;
            const float byp = (1.0f - a) * UNITY * raw[i];
            left[i]  = mu * limit(lv * cab[i] + byp);
            right[i] = mu * limit(lv * dry[i] + byp);
        }
        return;
    }
    if (echoRuns || verbRuns) { up(&f->hb[1], el, wl); up(&f->hb[2], er, wr); } else { memset(wl, 0, sizeof wl); memset(wr, 0, sizeof wr); }
    for (int i = 0; i < FB; i++) {
        lv += dlv; mu += dmute; a += dfx;
        const float byp = (1.0f - a) * UNITY * raw[i];
        left[i]  = mu * limit(lv * (a * L[i] + wl[i]) + byp);
        right[i] = mu * limit(lv * (a * R[i] + wr[i]) + byp);
    }
}
void UF_Process(UltimateFactory *f, const float *in, float *l, float *r, int n) {
    for (int i = 0; i + FB <= n; i += FB) block(f, in + i, l + i, r + i);      /* the cabinet wants blocks of 64 */
}
