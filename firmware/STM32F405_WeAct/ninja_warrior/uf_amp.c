/* Twelve guitar amplifiers.  Inside everything is in volts.
 *
 *   V1 > up 2x > [network > triode] x 1..3 > tone stack > phase inverter and power stage > down 2x > speaker load
 *
 * Network: coupling capacitor, dividers, gain pot with its bright capacitor, grid stopper and Miller
 * capacitance, cathode capacitor; solved exactly by tools/ninja_warrior/front/design.py for 17 positions of the
 * pot and fitted with three real poles.  Triodes: static curves with load line, grid conduction and, where
 * coupled directly, the cathode follower.  Tone stack: the circuit's own third-order response. */
#include "uf_front.h"
#include "uf_front_dsp.h"
#include "uf_front_tables.h"
#include <string.h>
const char *const UF_AMP_NAME[] = { "TWEED BASS", "BLACK TWIN", "AC30 TB", "PLEXI 1959", "JCM800", "SLO-100",
                                    "RECTIFIER", "5150", "MARK IIC+", "TWEED DLX", "JTM45", "HIWATT" };
#define VOLTS 1.5f                                                  /* input full scale, peak */
#define PI2 6.2831853f
#define FLOATS(t) ((int)(sizeof(t) / sizeof(float)))

void uf_parallel(uf_stage_c *c, const float b[4], const float a[4], float fs) {
    /* roots of s^3 + p s^2 + q s + r, all real: trigonometric solution, then Newton on the polynomial */
    const float i3 = 1.0f / a[3], p = a[2] * i3, q = a[1] * i3, r = a[0] * i3, p3 = p / 3.0f;
    const float Q = uf_max(p3 * p3 - q / 3.0f, 1e-12f), R = p3 * p3 * p3 - p3 * q * 0.5f + r * 0.5f, m = sqrtf(Q);
    const float th = acosf(uf_clamp(R / (Q * m), -1.0f, 1.0f)) / 3.0f;
    float s[3];
    for (int i = 0; i < 3; i++) s[i] = -2.0f * m * cosf(th + PI2 / 3.0f * (float)i) - p3;
    /* the largest is accurate; deflate for the other two */
    int k = 0;
    for (int i = 1; i < 3; i++) if (s[i] < s[k]) k = i;
    float x = s[k];
    for (int i = 0; i < 3; i++) x -= (((x + p) * x + q) * x + r) / ((3.0f * x + 2.0f * p) * x + q);
    const float u = p + x, v = -r / x, w = sqrtf(uf_max(u * u - 4.0f * v, 0.0f));      /* s^2 + u s + v */
    s[0] = x; s[1] = -0.5f * (u + w); s[2] = v / s[1];
    const float T = PI2 * 1000.0f * 0.5f / fs;
    c->d = b[3] * i3;
    for (int i = 0; i < 3; i++) {
        float y = s[i];
        for (int j = 0; j < 3; j++) if (j != i && fabsf(s[j] - y) < 1e-4f * fabsf(y)) y *= 1.0002f;   /* keep double roots apart */
        s[i] = y;
    }
    for (int i = 0; i < 3; i++) {
        const float y = s[i], res = (((b[3] * y + b[2]) * y + b[1]) * y + b[0]) * i3 / ((y - s[(i + 1) % 3]) * (y - s[(i + 2) % 3]));
        const float g = 1.0f / (1.0f - T * y), h = res * T * g;
        c->a[i] = (1.0f + T * y) * g; c->c[i] = h * (1.0f + c->a[i]); c->d += h;
    }
}
static float taper(float k, bool lg) { return lg ? (expf(3.4011974f * k) - 1.0f) / 29.0f : k; }
static void scale(uf_stage_c *c, float g) { for (int i = 0; i < 3; i++) c->c[i] *= g; c->d *= g; }

void uf_amp_init(uf_amp *a) { memset(a, 0, sizeof *a); a->type = a->want = -1; }
void uf_amp_set(uf_amp *a, bool on, int type, const uf_amp_knobs *kn) {
    type = type < 0 ? 0 : type >= UF_AMP_COUNT ? UF_AMP_COUNT - 1 : type;
    const uf_amp_model *m = &UF_AMP[type];
    uf_amp_c n;
    memset(&n, 0, sizeof n);
    const float *kp = &kn->gain; float k[7];
    for (int i = 0; i < 7; i++) k[i] = kp[i] >= 0.0f ? uf_min(kp[i], 1.0f) : 0.0f;             /* NaN: 0 */
    for (int i = 0; i < m->stages; i++) uf_row(&n.st[i], UF_AMP_NET[m->st[i].net], k[0] * (float)(m->st[i].pos - 1), m->st[i].pos - 1);
    scale(&n.st[0], VOLTS);
    /* tone stack: both polynomials are quadratic in each pot, so three positions give them exactly */
    float L[3][3], b[8] = { 0 };
    const float pot[3] = { k[3], k[1], k[2] };
    for (int i = 0; i < 3; i++) {
        const float x = taper(pot[i], m->log[i]);
        L[i][0] = 2.0f * (x - 0.5f) * (x - 1.0f); L[i][1] = 4.0f * x * (1.0f - x); L[i][2] = 2.0f * x * (x - 0.5f);
    }
    for (int i = 0; i < 27; i++) {
        const float w = L[2][i / 9] * L[1][i / 3 % 3] * L[0][i % 3];
        for (int j = 0; j < 8; j++) b[j] += w * m->stack[i][j];
    }
    const float drive = k[5] * k[5] * m->scale;
    if (m->early) { uf_parallel(&n.tone, b, b + 4, UF_FS); n.pa.d = drive; n.pa.a[0] = 0.0f; }
    else { uf_parallel(&n.pa, b, b + 4, UF_FS2); scale(&n.pa, drive); }
    /* presence: a first-order shelf in front of the power stage */
    const float T = 0.5f / UF_FS2; float z, p, hf = 1.0f;
    if (m->pres.nfb > 1.5f) { z = m->pres.w; p = z * expf(m->pres.k * (2.0f * k[4] - 1.0f)); }               /* flat in the centre */
    else if (m->pres.nfb > 0.5f) { z = m->pres.w; p = z * (1.0f + m->pres.k * k[4]); }                           /* less feedback at high frequencies */
    else { const float r = m->pres.k * (k[4] + 0.02f); p = m->pres.w / (1.0f + r); z = m->pres.w / r; }     /* r: pot over source resistance */
    hf = p / z;
    const float g = 1.0f / (1.0f + p * T);
    n.h0 = hf * (1.0f + z * T) * g; n.h1 = -hf * (1.0f - z * T) * g; n.a = (1.0f - p * T) * g;
    n.out = m->v * UF_AMP_TRIM[type] * 4.0f * k[6] * k[6];
    a->ready = false; __asm volatile("" ::: "memory");              /* the interrupt must not see it half written */
    a->next = n; a->want = type; a->want_on = on;
    __asm volatile("" ::: "memory");
    a->ready = true;
}

static void reset(uf_amp *a) {
    memset(&a->s, 0, sizeof a->s);
    a->s.rail = 1.0f; a->mute = 0.0f;
}
static void swap_type(uf_amp *a) {                                  /* while muted */
    const uf_amp_model *m = &UF_AMP[a->want];
    a->cur = a->next; a->type = a->want; a->glide = 0;
    reset(a);
    /* loudspeaker as the load: resonance at 90 Hz [EST], rising impedance above 2.5 kHz [EST] */
    const float w = PI2 * 90.0f / UF_FS, al = w / (2.0f * 1.3f), A = sqrtf(m->res), i0 = 1.0f / (1.0f + al / A);
    a->res[0] = (1.0f + al * A) * i0; a->res[1] = a->res[3] = -2.0f * cosf(w) * i0; a->res[2] = (1.0f - al * A) * i0; a->res[4] = (1.0f - al / A) * i0;
    const float t = tanf(PI2 * 0.5f * 2500.0f / UF_FS), q = 1.0f / (1.0f + t);
    a->rise[0] = (m->hf + t) * q; a->rise[1] = (t - m->hf) * q; a->rise[2] = (1.0f - t) * q;
}

/* power stage with the presence shelf; the tone stack sits in front of it or near the input */
UF_VARIANT pa_stack(uf_stage_s *s, const uf_stage_c *c, const uf_curve *T, float *x, int n, float *sf) { uf_tube(s, c, T, x, n, false, true, sf); }
UF_VARIANT pa_flat(uf_stage_s *s, const uf_stage_c *c, const uf_curve *T, float *x, int n, float *sf)  { uf_tube(s, c, T, x, n, false, false, sf); }

void uf_amp_run(uf_amp *a, float *x, int n) {
    if (a->ready) {
        a->enable = a->want_on;
        if (a->want == a->type) { a->goal = a->next; a->glide = UF_GLIDE; a->ready = false; }
        else if (a->type < 0 || a->mute <= 0.0f || a->on <= 0.0f) { swap_type(a); a->ready = false; }
    }
    if (a->type < 0 || (!a->enable && a->on <= 0.0f)) { if (a->glide) { a->cur = a->goal; a->glide = 0; } a->on = 0.0f; return; }
    const uf_amp_model *m = &UF_AMP[a->type];
    float on0 = a->on; const float st = (float)n * (1.0f / 288.0f);        /* 6 ms */
    if (on0 == 0.0f) { reset(a); a->mute = 1.0f; on0 = -2.0f; }              /* switched on: 12 ms for the filters to settle first */
    const float mu0 = a->mute;
    a->on = a->enable ? uf_min(on0 + st, 1.0f) : uf_max(on0 - st, 0.0f);
    if (on0 < 0.0f && a->on == 0.0f) a->on = 1e-6f;              /* 0 means idle */
    a->mute = a->ready ? uf_max(a->mute - st, 0.0f) : uf_min(a->mute + st, 1.0f);  /* still ready: another type waits for silence */
    const bool fade = on0 < 1.0f || a->on < 1.0f || mu0 < 1.0f || a->mute < 1.0f;
    float y[128], dry[64];
    if (fade) memcpy(dry, x, (size_t)n * sizeof *x);

    for (int at = 0, c; at < n; at += c) {
        float *const v = x + at, g0 = a->cur.out * a->s.rail;
        c = n - at;
        if (a->glide > 0) {                                         /* knobs moved: follow in steps of 16 samples */
            c = 16;
            uf_amp_c *const u = &a->cur; const uf_amp_c *const to = &a->goal;
            const float k = 1.0f / (float)a->glide--;
            for (int i = 0; i < m->stages; i++) uf_turn(&u->st[i], &to->st[i], &a->s.st[i], k);
            uf_turn(&u->pa, &to->pa, &a->s.pa, k);
            if (m->early) uf_turn(&u->tone, &to->tone, &a->s.tone, k);
            u->h0 = uf_to(u->h0, to->h0, k); u->h1 = uf_to(u->h1, to->h1, k); u->a = uf_to(u->a, to->a, k); u->out = uf_to(u->out, to->out, k);
        }
        uf_tube0(&a->s.st[0], &a->cur.st[0], &UF_AMP_CURVE[m->st[0].curve], v, c);
        if (m->early) uf_filter(&a->s.tone, &a->cur.tone, v, c);
        uf_up(&a->s.up, v, y, c);
        for (int i = 1; i < m->stages; i++) uf_tube1(&a->s.st[i], &a->cur.st[i], &UF_AMP_CURVE[m->st[i].curve], y, 2 * c);
        /* supply drop: less headroom, same small-signal gain */
        const float rail = 1.0f - m->sag * a->s.sag, h = 1.0f / rail;
        float sf[4] = { a->cur.h0 * h, a->cur.h1 * h, a->cur.a, a->s.shelf };
        (m->early ? pa_flat : pa_stack)(&a->s.pa, &a->cur.pa, &UF_AMP_CURVE[m->power], y, 2 * c, sf);
        a->s.shelf = sf[3];
        uf_down(&a->s.down, y, v, c);
        /* loudspeaker, level */
        const float b0 = a->res[0], b1 = a->res[1], b2 = a->res[2], a2 = a->res[4], q0 = a->rise[0], q1 = a->rise[1], qa = a->rise[2], step = 1.0f / (float)c;
        float s1 = a->s.lp[0], s2 = a->s.lp[1], sh = a->s.lp[2], sum = 0.0f, gain = g0;
        const float dg = (a->cur.out * rail - g0) * step;
        a->s.rail = rail;
        for (float *w = v, *const end = v + c; w != end; w++) {
            const float u = *w; sum += fabsf(u); gain += dg;
            const float f = b0 * u + s1; s1 = b1 * (u - f) + s2; s2 = b2 * u - a2 * f;          /* a1 = b1 */
            const float o = q0 * f + sh; sh = q1 * f + qa * o;
            *w = gain * o;
        }
        a->s.lp[0] = s1; a->s.lp[1] = s2; a->s.lp[2] = sh;
        a->s.sag += (float)c * (1.0f / (UF_FS * 0.06f)) * (uf_min(1.4f * sum * step * m->v, 1.0f) - a->s.sag);          /* 60 ms [EST] */
    }
    if (!uf_tidy((float *)&a->s, FLOATS(a->s))) { reset(a); memset(x, 0, (size_t)n * sizeof *x); return; }                                      /* NaN, infinity or nonsense came in */
    if (fade) {
        float o = uf_max(on0, 0.0f), u = mu0; const float i = 1.0f / (float)n, d1 = (uf_max(a->on, 0.0f) - o) * i, d2 = (a->mute - u) * i;
        for (int j = 0; j < n; j++) { o += d1; u += d2; x[j] = (1.0f - o) * dry[j] + o * u * x[j]; }
    }
}
