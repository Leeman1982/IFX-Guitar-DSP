#ifndef UF_FRONT_DSP_H
#define UF_FRONT_DSP_H
/* Inner loops shared by the drives and amps.  Private to uf_*.c. */
#include <math.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "uf_front_state.h"
#define UF_FS  47991.07f               /* PLLI2S: see ../bsp/audio */
#define UF_FS2 (2.0f * UF_FS)          /* nonlinear stages         */
/* The M4 runs a multiply and an add faster than a fused pair, and the PC result stays identical. */
#pragma GCC optimize ("fp-contract=off")

/* fminf/fmaxf are library calls on the Cortex-M4 */
static inline float uf_min(float a, float b) { return a < b ? a : b; }
static inline float uf_max(float a, float b) { return a > b ? a : b; }
static inline float uf_clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static inline float uf_db(float dB) { return expf(0.11512925f * dB); }

static inline uint32_t uf_cell(float pos) {                   /* clamped to 0..UF_CELLS-1 */
#if defined(__ARM_FEATURE_SAT) && __ARM_FEATURE_SAT
    return (uint32_t)__builtin_arm_usat((int32_t)pos, UF_CELL_BITS);
#else
    const int32_t i = pos < -1e9f ? 0 : pos > 1e9f ? UF_CELLS - 1 : (int32_t)pos;
    return (uint32_t)(i < 0 ? 0 : i > UF_CELLS - 1 ? UF_CELLS - 1 : i);
#endif
}

/* Real poles in parallel.  Every RC network has only real poles, and in this form its
 * coefficients can glide without ever becoming unstable. */
#define UF_POLES(s, c) const float a0 = (c)->a[0], a1 = (c)->a[1], a2 = (c)->a[2], \
        c0 = (c)->c[0], c1 = (c)->c[1], c2 = (c)->c[2], d = (c)->d; float s0 = (s)->s[0], s1 = (s)->s[1], s2 = (s)->s[2]
#define UF_FILT(x) (d * (x) + c0 * s0 + c1 * s1 + c2 * s2); s0 = a0 * s0 + (x); s1 = a1 * s1 + (x); s2 = a2 * s2 + (x)
#define UF_KEEP(s) (s)->s[0] = s0; (s)->s[1] = s1; (s)->s[2] = s2

/* 2x up and down: polyphase half-band of three all-passes, flat to 18 kHz, images and aliases
 * above 30 kHz 58 dB down. */
#define UF_H0 0.114475f
#define UF_H1 0.397837f
#define UF_H2 0.769943f
static inline void uf_up(uf_half *h, const float *x, float *y, int n) {
    float s0 = h->s0, s1 = h->s1, s2 = h->s2, s3 = h->s3;
    for (const float *const end = x + n; x != end; x++, y += 2) {
        const float u = *x, a = s0 + UF_H0 * (u - s1), b = s1 + UF_H2 * (a - s2), c = s0 + UF_H1 * (u - s3);
        s0 = u; s1 = a; s2 = b; s3 = c; y[0] = b; y[1] = c;
    }
    h->s0 = s0; h->s1 = s1; h->s2 = s2; h->s3 = s3;
}
static inline void uf_down(uf_half *h, const float *x, float *y, int n) {
    float s0 = h->s0, s1 = h->s1, s2 = h->s2, s3 = h->s3, o = h->s4, last = h->odd;
    for (const float *const end = y + n; y != end; x += 2, y++) {
        const float u = x[0], v = x[1], a = s0 + UF_H0 * (u - s1), b = s1 + UF_H2 * (a - s2), c = o + UF_H1 * (v - s3);
        s0 = u; s1 = a; s2 = b; s3 = c; o = v; *y = 0.5f * (b + last); last = c;
    }
    h->s0 = s0; h->s1 = s1; h->s2 = s2; h->s3 = s3; h->s4 = o; h->odd = last;
}

static inline void uf_filter(uf_stage_s *s, const uf_stage_c *c, float *x, int n) {
    UF_POLES(s, c);
    for (int i = 0; i < n; i++) { const float u = x[i]; x[i] = UF_FILT(u); }
    UF_KEEP(s);
}

/* One tube stage: network in front of the grid, grid current charging the coupling capacitor
 * (bias shift, "blocking"), and the static curve.  The network's coefficients already contain
 * the scale of the table, so its output is a position in cells.
 *
 * Against aliasing the curve is not sampled: the output is its mean over the straight line
 * between two input samples (first-order antiderivative method).  Two samples per turn: they
 * share one division, nothing has to be copied from "new" to "old", and the slow bias shift
 * is done once. */
static inline __attribute__((always_inline)) void uf_load(const uf_cellf *q, float *A, float *B, float *C) {
#if defined(__arm__)                                               /* the compiler makes three loads of it: 2 cycles more */
    register float a __asm("s13"), b __asm("s14"), c __asm("s15");
    __asm("vldmia %3, {s13-s15}" : "=t"(a), "=t"(b), "=t"(c) : "r"(q), "m"(*q));
    *A = a; *B = b; *C = c;
#else
    *A = q->A; *B = q->B; *C = q->C;
#endif
}
/* the mean is N / D */
#define UF_TUBE1(u_, p0, F0, p1, F1, N, D) { \
        float A, B, C, u = u_; \
        if (shelf) { const float f = h0 * u + sh; sh = h1 * u + ha * f; u = f; } \
        if (poles) { p1 = UF_FILT(u); } else p1 = d * u; \
        if (bias) p1 -= b; \
        uf_load(&tab[uf_cell(p1 + of)], &A, &B, &C); \
        F1 = A + p1 * (B + p1 * C); \
        const float dp = p1 - p0; \
        if (fabsf(dp) > 0.06f) { N = F1 - F0; D = dp; } else { N = B + C * (p0 + p1); D = 1.0f; } }

/* Written once, compiled in the variants below.  sf: an optional first-order shelf in front {h0, h1, a, state} */
static inline __attribute__((always_inline)) void uf_tube(uf_stage_s *s, const uf_stage_c *c, const uf_curve *T, float *x, int n, const bool bias, const bool poles, float *sf) {
    UF_POLES(s, c);
    const bool shelf = sf != 0;
    const float of = T->offset, xc = T->grid - of, ka = T->charge, kr = T->leak, h0 = shelf ? sf[0] : 0.0f, h1 = shelf ? sf[1] : 0.0f, ha = shelf ? sf[2] : 0.0f;
    const uf_cellf *const tab = T->cell;
    float b = s->bias, p0 = s->pos, F0 = s->F, sh = shelf ? sf[3] : 0.0f, p1, F1;
    for (const float *const end = x + n; x != end; x += 2) {
        const float v = x[1];
        float N, D, M, E;
        UF_TUBE1(x[0], p0, F0, p1, F1, N, D)
        UF_TUBE1(v, p1, F1, p0, F0, M, E)
        const float r = 1.0f / (D * E);
        x[0] = N * E * r; x[1] = M * D * r;
        if (bias) { const float e = p1 > xc ? p1 - xc : 0.0f; b = kr * b + ka * (p0 > xc ? e + (p0 - xc) : e); }
    }
    UF_KEEP(s);
    s->bias = b; s->pos = p0; s->F = F0;
    if (shelf) sf[3] = sh;
}
#define UF_VARIANT static __attribute__((noinline, unused)) void
UF_VARIANT uf_tube1_bias(uf_stage_s *s, const uf_stage_c *c, const uf_curve *T, float *x, int n)  { uf_tube(s, c, T, x, n, true, true, 0); }
UF_VARIANT uf_tube1_plain(uf_stage_s *s, const uf_stage_c *c, const uf_curve *T, float *x, int n) { uf_tube(s, c, T, x, n, false, true, 0); }
static inline void uf_tube1(uf_stage_s *s, const uf_stage_c *c, const uf_curve *T, float *x, int n) { (T->charge != 0.0f ? uf_tube1_bias : uf_tube1_plain)(s, c, T, x, n); }

/* Sampled curve, for stages that stay almost linear. */
static inline void uf_tube0(uf_stage_s *s, const uf_stage_c *c, const uf_curve *T, float *x, int n) {
    UF_POLES(s, c);
    const uf_cellf *const tab = T->cell;
    const float of = T->offset;
    float p = s->pos;
    for (const float *const end = x + n; x != end; x++) {
        const float u = *x;
        p = UF_FILT(u);
        const uf_cellf *const q = &tab[uf_cell(p + of)];
        const float h = p * q->C;
        *x = q->B + (h + h);
    }
    UF_KEEP(s);
    s->pos = p;
}

/* One filter from a table of rows {a, gain at DC of each pole, d}, between two rows. */
static inline void uf_row(uf_stage_c *c, const float *r, float pos, int last) {
    int j = (int)pos;
    if (j > last - 1) j = last > 0 ? last - 1 : 0;
    const float w = last > 0 ? pos - (float)j : 0.0f, *const p = r + 7 * j, *const q = last > 0 ? p + 7 : p;
    for (int i = 0; i < 3; i++) { c->a[i] = p[i] + w * (q[i] - p[i]); c->c[i] = (p[i + 3] + w * (q[i + 3] - p[i + 3])) * (1.0f - c->a[i]); }
    c->d = p[6] + w * (q[6] - p[6]);
}
/* Third-order transfer function with real poles (b, a: rising powers of s / (2 pi 1 kHz)) to three
 * parallel sections, bilinear, at the rate fs.  Main loop only. */
void uf_parallel(uf_stage_c *c, const float b[4], const float a[4], float fs);
/* A turned knob: coefficients move in equal steps, k = 1 / steps left.  The gain of each pole at DC moves, not
 * its residue, and its state is scaled along; otherwise a slow pole would make the output jump. */
#define UF_GLIDE 192                                                /* steps of 16 samples: 64 ms */
static inline float uf_to(float a, float b, float k) { return a + k * (b - a); }
static inline void uf_turn(uf_stage_c *c, const uf_stage_c *to, uf_stage_s *s, float k) {
    for (int i = 0; i < 3; i++) {
        if (c->a[i] == to->a[i]) { c->c[i] = uf_to(c->c[i], to->c[i], k); continue; }
        const float q = 1.0f / (1.0f - c->a[i]), a = uf_to(c->a[i], to->a[i], k), b = 1.0f - a;
        c->c[i] = uf_to(c->c[i] * q, to->c[i] / (1.0f - to->a[i]), k) * b;
        s->s[i] *= b > 1e-6f ? 1.0f / (q * b) : 1.0f;
        c->a[i] = a;
    }
    c->d = uf_to(c->d, to->d, k);
}
/* Clears values too small to matter, before they become denormal.  False: something is not a number or far too large. */
static inline bool uf_tidy(float *s, int n) {
    for (int i = 0; i < n; i++) {
        uint32_t u; memcpy(&u, &s[i], 4); u &= 0x7FFFFFFFu;
        if (u - 0x26901D7Du < 0x49742400u - 0x26901D7Du) continue;  /* 1e-15 .. 1e6, the normal case, in one comparison */
        if (u >= 0x49742400u) return false;
        s[i] = 0.0f;
    }
    return true;
}
#endif
