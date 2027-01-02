/* Tuner.  At fs/8: normalised autocorrelation (McLeod and Wyvill) finds the note, then the phase that each
 * harmonic gains between two overlapping Hann windows gives the exact frequency.  The interrupt only filters
 * and stores; each call of uf_tuner_hz does one slice of the sums. */
#include "uf_front.h"
#include "uf_front_dsp.h"
#include <string.h>
enum { N = UF_TUNE_N, LAGS = UF_TUNE_LAGS, SLICE = 12 };
#define RATE (UF_FS / 8.0f)

void uf_tuner_init(uf_tuner *t) { memset(t, 0, sizeof *t); }
void uf_tuner_feed(uf_tuner *t, const float *x, int n) {
    /* two second-order low passes, 1.4 kHz, Butterworth (state variable form) */
    const float g = 0.0919f, k1 = 1.8477591f, k2 = 0.76536686f, a = 1.0f / (1.0f + g * (g + k1)), b = 1.0f / (1.0f + g * (g + k2));
    float *z = t->z; int ph = t->phase;
    for (int i = 0; i < n; i++) {
        float v3 = x[i] - z[1], v1 = a * (z[0] + g * v3), v2 = z[1] + g * v1;
        z[0] = v1 + v1 - z[0]; z[1] = v2 + v2 - z[1];
        v3 = v2 - z[3]; v1 = b * (z[2] + g * v3); v2 = z[3] + g * v1;
        z[2] = v1 + v1 - z[2]; z[3] = v2 + v2 - z[3];
        if (++ph == 8) {
            ph = 0;
            const int f = t->fill;
            if (f < N) { t->x[f] = (int16_t)uf_clamp(65536.0f * v2, -32000.0f, 32000.0f); __asm volatile("" ::: "memory"); t->fill = f + 1; }
        }
    }
    if (!(z[0] + z[1] + z[2] + z[3] < 1e9f)) memset(z, 0, sizeof t->z);                  /* NaN or infinity came in */
    uf_tidy(z, 4);
    t->phase = ph;
}
static float nsdf(const int16_t *x, int lag) {                      /* -1..1 */
    int64_t r = 0, e = 0;
    for (const int16_t *p = x, *q = x + lag, *const end = x + N; q != end; p++, q++) { const int32_t a = *p, b = *q; r += a * b; e += a * a + b * b; }
    return e > 0 ? 2.0f * (float)r / (float)e : 0.0f;
}
static float top(float a, float b, float c) { const float d = a - 2.0f * b + c; return d < 0.0f ? uf_clamp(0.5f * (a - c) / d, -0.6f, 0.6f) : 0.0f; }

/* height of a peak at m[0], between the samples; 0: no peak */
static float height(const float *m) { return m[0] > 0.0f && m[0] >= m[-1] && m[0] >= m[1] ? m[0] - 0.25f * (m[-1] - m[1]) * top(m[-1], m[0], m[1]) : 0.0f; }
/* phase step of a partial near f between the windows 0..511 and 256..767; their magnitudes in *w */
static float residual(const int16_t *x, float f, float *w) {
    const float o = 6.2831853f * f / RATE, rc = cosf(o), rs = sinf(o), hc = 0.99992470f, hs = 0.01227154f;      /* 2 pi / 512 */
    float c = 1.0f, s = 0.0f, h = 1.0f, k = 0.0f, ar = 0, ai = 0, br = 0, bi = 0;
    for (int i = 0; i < N; i++) {
        const float v = (float)x[i], re = v * c, im = v * s, q = 0.5f * h;
        if (i < 512) { const float u = 0.5f - q; ar += u * re; ai += u * im; }
        if (i >= 256) { const float u = 0.5f + q; br += u * re; bi += u * im; }
        float t = c * rc - s * rs; s = s * rc + c * rs; c = t;
        t = h * hc - k * hs; k = k * hc + h * hs; h = t;
    }
    *w = sqrtf((ar * ar + ai * ai) * 1e-6f) * sqrtf((br * br + bi * bi) * 1e-6f);
    return atan2f(ai * br - ar * bi, ar * br + ai * bi);
}
static float evaluate(uf_tuner *t) {
    const float *m = t->nsdf;
    int64_t e = 0;
    for (int i = 0; i < N; i++) e += (int32_t)t->x[i] * t->x[i];
    if (e < (int64_t)N * 40 * 40) return 0.0f;                      /* below -64 dB */
    int l = 4; float best = 0.0f;                                   /* 4: 1.5 kHz */
    while (l < LAGS - 1 && m[l] > 0.0f) l++;                        /* leave the peak at lag 0 */
    for (int i = l; i < LAGS - 1; i++) best = uf_max(best, height(m + i));
    if (best < 0.75f) return 0.0f;
    while (l < LAGS - 1 && height(m + l) < 0.87f * best) l++;       /* the first high peak is the period */
    if (l >= LAGS - 1) return 0.0f;
    float T = (float)l + top(m[l - 1], m[l], m[l + 1]);
    for (int k = 2; (float)k * T < 0.55f * (float)N; k = k < 4 ? k + 1 : k + k / 2) {
        int c = (int)((float)k * T + 0.5f); float a = nsdf(t->x, c - 1), b = nsdf(t->x, c), d = nsdf(t->x, c + 1);
        while (d > b && c < (int)((float)k * T) + 3) { c++; a = b; b = d; d = nsdf(t->x, c + 1); }
        while (a > b && c > (int)((float)k * T) - 2) { c--; d = b; b = a; a = nsdf(t->x, c - 1); }
        if (b < 0.5f) break;
        T = ((float)c + top(a, b, d)) / (float)k;
    }
    float f = RATE / T, sum = 0.0f, all = 0.0f;
    for (int h = 1; h <= 6 && (float)h * f < 1300.0f; h++) {
        float w; const float r = residual(t->x, (float)h * f, &w);
        sum += w * (f + r * (RATE / (6.2831853f * 256.0f)) / (float)h); all += w;
        if (all > 0.0f) f = sum / all;
    }
    return f;
}
float uf_tuner_hz(uf_tuner *t) {
    if (t->fill < N) return t->hz;
    if (t->lag < LAGS) {
        for (int i = 0; i < SLICE && t->lag < LAGS; i++, t->lag++) t->nsdf[t->lag] = nsdf(t->x, t->lag);
        return t->hz;
    }
    const float f = evaluate(t);
    if (f > 0.0f && fabsf(f - t->last) < 0.02f * f) { t->hz = t->hz > 0.0f && fabsf(f - t->hz) < 0.02f * f ? t->hz + 0.5f * (f - t->hz) : f; t->lost = 0; }   /* steady */
    else if (++t->lost >= 3) t->hz = 0.0f;
    t->last = f;
    t->lag = 0; __asm volatile("" ::: "memory"); t->fill = 0;       /* afresh: samples were missed meanwhile; a value every 0.15 s */
    return t->hz;
}
