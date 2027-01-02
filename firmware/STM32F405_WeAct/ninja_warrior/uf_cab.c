#include "uf_front.h"
#include "uf_front_dsp.h"
#include "uf_front_tables.h"
#include <string.h>

/* ---- 128-point real FFT: 64 complex points in two radix-8 passes ------------- */
#define R8 0.70710678f
/* eight complex inputs r0,i0..r7,i7 -> DFT in natural order, in the same names */
#define BFLY8 \
    { float a, b, c, e; \
    a = r0 - r4; r0 += r4; b = i0 - i4; i0 += i4; r4 = a; i4 = b; \
    a = r2 - r6; r2 += r6; b = i2 - i6; i2 += i6; r6 = a; i6 = b; \
    a = r1 - r5; r1 += r5; b = i1 - i5; i1 += i5; r5 = a; i5 = b; \
    a = r3 - r7; r3 += r7; b = i3 - i7; i3 += i7; r7 = a; i7 = b; \
    a = r0 - r2; r0 += r2; b = i0 - i2; i0 += i2; r2 = a; i2 = b; \
    a = r1 - r3; r1 += r3; b = i1 - i3; i1 += i3; \
    /* X2, X6 = (r2,i2) -+ j (a,b) */ \
    c = r2 - b; e = i2 + a; r2 += b; i2 -= a;  /* X2 in r2,i2; X6 in c,e */ \
    a = r0 - r1; r0 += r1; b = i0 - i1; i0 += i1;  /* X0 in r0,i0; X4 in a,b */ \
    /* odd outputs: p = x0-x4, q = -j (x2-x6), then w8 and w8^3 on the others */ \
    r1 = r4 + i6; r3 = r4 - i6; i1 = i4 - r6; i3 = i4 + r6;          /* p -+ j q        */ \
    r4 = a; i4 = b; r6 = c; i6 = e; \
    a = r5 + i7; b = i5 - r7; c = r5 - i7; e = i5 + r7;              /* (x1-x5) -+ j(x3-x7) */ \
    r5 = R8 * (a + b); i5 = R8 * (b - a);                            /* times w8        */ \
    r7 = R8 * (e - c); i7 = -R8 * (c + e);                           /* times w8^3      */ \
    a = r1 - r5; r1 += r5; b = i1 - i5; i1 += i5; r5 = a; i5 = b; \
    a = r3 - r7; r3 += r7; b = i3 - i7; i3 += i7; r7 = a; i7 = b; }

static inline void fft64(float *restrict re, float *restrict im, float *restrict ore, float *restrict oim) {
    const float *w = UF_TW64;
    for (int n = 0; n < 8; n++, re += 2, im += 2) {
        float r0 = re[0], i0 = im[0], r1 = re[16], i1 = im[16], r2 = re[32], i2 = im[32], r3 = re[48], i3 = im[48],
              r4 = re[64], i4 = im[64], r5 = re[80], i5 = im[80], r6 = re[96], i6 = im[96], r7 = re[112], i7 = im[112];
        BFLY8
        re[0] = r0; im[0] = i0;
#define TW(k) { const float c_ = *w++, s_ = *w++; re[16 * k] = r##k * c_ - i##k * s_; im[16 * k] = r##k * s_ + i##k * c_; }
        TW(1) TW(2) TW(3) TW(4) TW(5) TW(6) TW(7)
    }
    re -= 16; im -= 16;
    for (int k = 0; k < 8; k++, re += 16, im += 16, ore += 2, oim += 2) {
        float r0 = re[0], i0 = im[0], r1 = re[2], i1 = im[2], r2 = re[4], i2 = im[4], r3 = re[6], i3 = im[6],
              r4 = re[8], i4 = im[8], r5 = re[10], i5 = im[10], r6 = re[12], i6 = im[12], r7 = re[14], i7 = im[14];
        BFLY8
        ore[0] = r0; oim[0] = i0; ore[16] = r1; oim[16] = i1; ore[32] = r2; oim[32] = i2; ore[48] = r3; oim[48] = i3;
        ore[64] = r4; oim[64] = i4; ore[80] = r5; oim[80] = i5; ore[96] = r6; oim[96] = i6; ore[112] = r7; oim[112] = i7;
    }
}
/* x[128] is used as work space; X: bins 0..64 */
static void rfft(float *restrict x, float *restrict X) {
    fft64(x, x + 1, X, X + 1);
    const float a = X[0], b = X[1];
    X[0] = a + b; X[1] = 0.0f; X[128] = a - b; X[129] = 0.0f;
    const float *w = UF_TW128;
    for (int k = 1; k <= 32; k++, w += 2) {
        float *p = X + 2 * k, *q = X + 128 - 2 * k;
        const float ar = 0.5f * (p[0] + q[0]), ai = 0.5f * (p[1] - q[1]), br = 0.5f * (p[1] + q[1]), bi = 0.5f * (q[0] - p[0]);
        const float tr = br * w[0] - bi * w[1], ti = br * w[1] + bi * w[0];
        p[0] = ar + tr; p[1] = ai + ti; q[0] = ar - tr; q[1] = ti - ai;
    }
}
/* Y: bins 0..64 (destroyed) */
static void irfft(float *restrict Y, float *restrict y) {
    const float a = Y[0], b = Y[128];
    const float h = 0.5f / 64.0f;
    Y[0] = h * (a + b); Y[1] = h * (a - b);
    const float *w = UF_TW128;
    for (int k = 1; k <= 32; k++, w += 2) {
        float *p = Y + 2 * k, *q = Y + 128 - 2 * k;
        const float ar = h * (p[0] + q[0]), ai = h * (p[1] - q[1]), tr = h * (p[0] - q[0]), ti = h * (p[1] + q[1]);
        const float br = tr * w[0] + ti * w[1], bi = ti * w[0] - tr * w[1];
        p[0] = ar - bi; p[1] = ai + br; q[0] = ar + bi; q[1] = br - ai;
    }
    fft64(Y + 1, Y, y + 1, y);                                       /* re and im swapped: inverse */
}

/* ---- spectrum products ------------------------------------------------------- *
 * Four bins at a time over n partitions, so the sums stay in registers.  The input
 * spectra run backwards in time, the response forwards. */
#define ROW 130
static inline void mac4(float *acc, const float *X, const float *H, int n) {
    if (n <= 0) return;
#if defined(__arm__)
    __asm volatile(
        "vldmia %[a], {s0-s7}\n"
        "1: vldmia %[x], {s8-s15}\n"
        "vldmia %[h], {s16-s23}\n"
        "sub.w %[x], %[x], #520\n"
        "vmul.f32 s24, s8, s16\n  vmul.f32 s25, s9, s17\n  vmul.f32 s26, s8, s17\n  vmul.f32 s27, s9, s16\n"
        "vmul.f32 s28, s10, s18\n vmul.f32 s29, s11, s19\n vmul.f32 s30, s10, s19\n vmul.f32 s31, s11, s18\n"
        "vadd.f32 s0, s0, s24\n   vadd.f32 s1, s1, s26\n   vadd.f32 s2, s2, s28\n   vadd.f32 s3, s3, s30\n"
        "vsub.f32 s0, s0, s25\n   vadd.f32 s1, s1, s27\n   vsub.f32 s2, s2, s29\n   vadd.f32 s3, s3, s31\n"
        "add.w %[h], %[h], #520\n"
        "vmul.f32 s24, s12, s20\n vmul.f32 s25, s13, s21\n vmul.f32 s26, s12, s21\n vmul.f32 s27, s13, s20\n"
        "vmul.f32 s28, s14, s22\n vmul.f32 s29, s15, s23\n vmul.f32 s30, s14, s23\n vmul.f32 s31, s15, s22\n"
        "subs %[n], #1\n"
        "vadd.f32 s4, s4, s24\n   vadd.f32 s5, s5, s26\n   vadd.f32 s6, s6, s28\n   vadd.f32 s7, s7, s30\n"
        "vsub.f32 s4, s4, s25\n   vadd.f32 s5, s5, s27\n   vsub.f32 s6, s6, s29\n   vadd.f32 s7, s7, s31\n"
        "bne 1b\n"
        "vstmia %[a], {s0-s7}\n"
        : [x] "+r"(X), [h] "+r"(H), [n] "+r"(n) : [a] "r"(acc)
        : "cc", "memory", "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11", "s12", "s13", "s14", "s15",
          "s16", "s17", "s18", "s19", "s20", "s21", "s22", "s23", "s24", "s25", "s26", "s27", "s28", "s29", "s30", "s31");
#else
    for (; n > 0; n--, X -= ROW, H += ROW)
        for (int k = 0; k < 8; k += 2) {
            acc[k] = acc[k] + X[k] * H[k] - X[k + 1] * H[k + 1];
            acc[k + 1] = acc[k + 1] + X[k] * H[k + 1] + X[k + 1] * H[k];
        }
#endif
}
static void convolve(const uf_cab *c, const uf_cab_sel *s, float *y) {       /* y[128]; the last 64 are the output */
    float Y[130];
    memset(Y, 0, sizeof Y);
    const int w = c->w;                                              /* newest spectrum; older ones below, then wrap */
    const float *H = ((const uf_ir *)s->ir)->bin[0];
    for (int g = 0; g < 16; g++) {
        const int n = s->parts[g], m = n < w + 1 ? n : w + 1;
        mac4(Y + 8 * g, c->fdl[w] + 8 * g, H + 8 * g, m);
        mac4(Y + 8 * g, c->fdl[UF_IR_PARTS - 1] + 8 * g, H + 8 * g + ROW * m, n - m);
    }
    for (int p = 0; p < s->parts[16]; p++) Y[128] += c->fdl[(w - p) & (UF_IR_PARTS - 1)][128] * H[ROW * p + 128];
    irfft(Y, y);
}

/* ---- choosing a response ----------------------------------------------------- */
#ifdef UF_HOST
const uf_user_irs *uf_user_ir_host;                                 /* tests point this at their own image */
#define USER uf_user_ir_host
#else
#define USER ((const uf_user_irs *)UF_USER_IR_ADDR)
#endif
static bool finite_ir(const uf_ir *ir) {
    const uint32_t *w = (const uint32_t *)(const void *)ir;
    for (uint32_t i = 0; i < sizeof *ir / 4; i++) if ((w[i] & 0x7F800000u) >= 0x45800000u) return false;   /* |x| >= 4096, inf, NaN */
    return true;
}
static const uf_ir *user_ir(int slot) {
    const uf_user_irs *u = USER;
    if (!u || slot < 0 || slot > 3 || u->magic != UF_USER_IR_MAGIC || u->count > 4 || (uint32_t)slot >= u->count) return 0;
    if (!memchr(u->slot[slot].name, 0, sizeof u->slot[slot].name) || !u->slot[slot].name[0]) return 0;
    const uint32_t *w = (const uint32_t *)(const void *)&u->ir[slot];
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < sizeof(uf_ir) / 4; i++) h = (h ^ w[i]) * 16777619u;
    return h == u->slot[slot].sum && finite_ir(&u->ir[slot]) ? &u->ir[slot] : 0;
}
const char *uf_cab_user_name(int slot) { return user_ir(slot) ? USER->slot[slot].name : 0; }

/* Speakers have little treble, and it dies first: the products that could only add something
 * 45 dB below the whole response are skipped. */
static void find_parts(uf_cab_sel *s) {
    const uf_ir *ir = s->ir;
    float total = 0.0f;
    for (int p = 0; p < UF_IR_PARTS; p++) for (int k = 0; k < ROW; k++) total += ir->bin[p][k] * ir->bin[p][k];
    const float floor = 3e-5f / 17.0f * total;
    for (int g = 0; g < 17; g++) {
        float tail = 0.0f; int n = UF_IR_PARTS;
        for (; n > 0; n--) {
            const float *h = ir->bin[n - 1] + 8 * g;
            for (int k = 0; k < (g < 16 ? 8 : 2); k++) tail += h[k] * h[k];
            if (tail > floor) break;
        }
        s->parts[g] = (uint8_t)n;
    }
}
void uf_cab_init(uf_cab *c) {
    memset(c, 0, sizeof *c);
    c->type = -1;
}
void uf_cab_set(uf_cab *c, bool on, int type, float lo, float hi) {
    uf_cab_sel s = c->next;
    if (type != c->type) {
        s.ir = type < 0 ? 0 : type < UF_CAB_COUNT ? &UF_CAB_IR[type] : user_ir(type - UF_CAB_COUNT);
        if (!s.ir) s.ir = &UF_CAB_IR[0];                             /* slot gone: a factory cab instead */
        find_parts(&s);
        c->type = type;
    }
    s.on = on;
    /* second-order Butterworth cuts (state variable form), 0 = off */
    s.lo = lo > 0.0f ? tanf(3.14159265f * uf_clamp(lo, 20.0f, 1000.0f) / UF_FS) : 0.0f;
    s.hi = hi > 0.0f ? 1.0f / tanf(3.14159265f * uf_clamp(hi, 1000.0f, 20000.0f) / UF_FS) : 0.0f;     /* inverse, so that off is 0 too */
    c->ready = false; __asm volatile("" ::: "memory");               /* the interrupt must not see it half written */
    c->next = s;      __asm volatile("" ::: "memory");
    c->ready = true;
}

/* ---- audio ------------------------------------------------------------------- */
/* state variable filter; g0 > g1: cutoff (high pass) or its inverse (low pass) gliding within the block */
static void svf(float *z, const float *x, float *out, int n, float g0, float g1, bool high) {
    const float dg = (g1 - g0) / (float)n;
    float s1 = z[0], s2 = z[1], p = g0;
    if (g0 == g1) {
        const float g = high ? g0 : 1.0f / g0, a1 = 1.0f / (1.0f + g * (g + 1.41421356f)), a2 = g * a1;
        for (int i = 0; i < n; i++) {
            const float v3 = x[i] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + g * v1;
            s1 = v1 + v1 - s1; s2 = v2 + v2 - s2;
            out[i] = high ? x[i] - 1.41421356f * v1 - v2 : v2;
        }
    } else for (int i = 0; i < n; i++) {
        p += dg;
        const float g = high ? p : 1.0f / uf_max(p, 1e-3f), v3 = x[i] - s2, v1 = (s1 + g * v3) / (1.0f + g * (g + 1.41421356f)), v2 = s2 + g * v1;
        s1 = v1 + v1 - s1; s2 = v2 + v2 - s2;
        out[i] = high ? x[i] - 1.41421356f * v1 - v2 : v2;
    }
    z[0] = s1; z[1] = s2;
}
static float approach(float a, float b, float eps) { const float c = a + 0.15f * (b - a); return fabsf(c - b) < eps ? b : c; }
#define FADE (1.0f / 6.0f)                                           /* blocks of 1.33 ms */

void uf_cab_run(uf_cab *c, const float *in, float *out, int n) {
    if (n != 64) return;
    if (c->ready && c->fade <= 0.0f) {
        if (c->next.ir != c->cur.ir || c->next.on != c->cur.on) {
            c->old = c->cur;
            c->fade = 1.0f;
            if (c->next.on && !c->old.on) {
                memset(c->fdl, 0, sizeof c->fdl); memset(c->prev, 0, sizeof c->prev); memset(c->z, 0, sizeof c->z);
                c->lo = c->next.lo; c->hi = c->next.hi;
            }
        }
        c->cur = c->next;
        c->ready = false;
    }
    /* overlap-save: the transform sees the last block and this one */
    float x[128], y[128]; bool bad = false;
    for (int i = 0; i < 64; i++) { const float v = in[i]; x[i] = c->prev[i]; if (!(fabsf(v) < 1e6f)) bad = true; x[i + 64] = c->prev[i] = v; }
    if (bad) { memset(x + 64, 0, 64 * sizeof *x); memset(c->prev, 0, sizeof c->prev); }       /* NaN or nonsense at the input */
    const bool fade = c->fade > 0.0f;
    if (!c->cur.on && (!fade || !c->old.on)) { c->fade = 0.0f; memcpy(out, c->prev, sizeof c->prev); return; }
    c->w = (uint8_t)((c->w + 1) & (UF_IR_PARTS - 1));
    rfft(x, c->fdl[c->w]);

    const uf_cab_sel *const s = c->cur.on ? &c->cur : &c->old;       /* switching off: the old cabinet, cuts as they were, fades out */
    const bool both = fade && c->cur.on && c->old.on;
    convolve(c, s, y);
    const float *src = y + 64;                                       /* copies go through the slow library memcpy, so the filters do them */
    float o[128];
    if (both) { convolve(c, &c->old, o); float f = c->fade; for (int i = 64; i < 128; i++) { f -= FADE / 64.0f; y[i] += uf_max(f, 0.0f) * (o[i] - y[i]); } }
    const float l1 = approach(c->lo, s->lo, 2e-5f), h1 = approach(c->hi, s->hi, 2e-3f);
    if (c->lo > 0.0f || l1 > 0.0f) { svf(c->z, src, out, 64, c->lo, l1, true); src = out; } else c->z[0] = c->z[1] = 0.0f;
    if (!(c->hi > 0.0f)) c->z[3] = src[0];                           /* engaged from off: as if it had been wide open all the time */
    if (c->hi > 0.0f || h1 > 0.0f) { svf(c->z + 2, src, out, 64, c->hi, h1, false); src = out; } else c->z[2] = c->z[3] = 0.0f;
    if (src != out) memcpy(out, src, 64 * sizeof *out);
    c->lo = l1; c->hi = h1;
    if (fade && !both) {                                             /* on or off: against the direct signal, behind the cuts */
        float f = c->fade; const float *const d = c->prev;
        for (int i = 0; i < 64; i++) { f -= FADE / 64.0f; const float g = uf_max(f, 0.0f), w = c->cur.on ? 1.0f - g : g; out[i] = d[i] + w * (out[i] - d[i]); }
    }
    if (fade) { c->fade -= FADE; if (c->fade < 0.01f) c->fade = 0.0f; }
}
