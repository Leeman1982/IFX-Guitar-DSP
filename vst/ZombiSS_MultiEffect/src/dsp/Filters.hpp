// Small, modulation-safe filter building blocks (TPT / trapezoidal SVF).
#pragma once
#include <cmath>
#include <algorithm>

namespace zdsp {

constexpr float kPi = 3.14159265358979323846f;

inline float dbToGain(float db) { return std::pow(10.0f, db * 0.05f); }

// Rational tanh approximation, |err| < 2e-4 over the whole real line after clamping.
inline float fastTanh(float x) {
    if (x > 4.97f) return 1.0f;
    if (x < -4.97f) return -1.0f;
    const float x2 = x * x;
    return x * (135135.0f + x2 * (17325.0f + x2 * (378.0f + x2))) /
           (135135.0f + x2 * (62370.0f + x2 * (3150.0f + x2 * 28.0f)));
}

// First-order TPT filter: lp/hp outputs from one state.
struct OnePole {
    float G = 0, s = 0;
    void set(float fc, float fs) {
        fc = std::min(fc, 0.49f * fs);
        const float g = std::tan(kPi * fc / fs);
        G = g / (1.0f + g);
    }
    void reset() { s = 0; }
    inline float lp(float x) { const float v = (x - s) * G; const float y = v + s; s = y + v; return y; }
    inline float hp(float x) { return x - lp(x); }
};

// Andy Simper's linear trapezoidal SVF with mixing coefficients.
struct Svf {
    float a1 = 0, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0;
    float ic1 = 0, ic2 = 0;
    void reset() { ic1 = ic2 = 0; }
    void core(float g, float k) {
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    static float warp(float fc, float fs) { return std::tan(kPi * std::min(fc, 0.49f * fs) / fs); }
    void lowpass(float fc, float q, float fs)  { core(warp(fc, fs), 1.0f / q); m0 = 0; m1 = 0; m2 = 1; }
    void highpass(float fc, float q, float fs) { const float k = 1.0f / q; core(warp(fc, fs), k); m0 = 1; m1 = -k; m2 = -1; }
    void bell(float fc, float q, float db, float fs) {
        const float A = std::pow(10.0f, db / 40.0f); const float k = 1.0f / (q * A);
        core(warp(fc, fs), k); m0 = 1; m1 = k * (A * A - 1.0f); m2 = 0;
    }
    void lowShelf(float fc, float q, float db, float fs) {
        const float A = std::pow(10.0f, db / 40.0f); const float k = 1.0f / q;
        core(warp(fc, fs) / std::sqrt(A), k); m0 = 1; m1 = k * (A - 1.0f); m2 = A * A - 1.0f;
    }
    void highShelf(float fc, float q, float db, float fs) {
        const float A = std::pow(10.0f, db / 40.0f); const float k = 1.0f / q;
        core(warp(fc, fs) * std::sqrt(A), k); m0 = A * A; m1 = k * (1.0f - A) * A; m2 = 1.0f - A * A;
    }
    inline float run(float v0) {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        return m0 * v0 + m1 * v1 + m2 * v2;
    }
};

// Marshall-style passive treble/bass/middle tone stack.
// H(s) derived symbolically (nodal analysis) for C1=470p, C2=C3=22n,
// R1=220k treble, R2=1M bass, R3=25k middle, R4=33k slope. Discretised with
// the bilinear transform in double precision (3rd-order direct form is
// coefficient-sensitive at 4x rates).
struct ToneStack {
    double b[4]{}, a[4]{}, z[3]{};
    void reset() { z[0] = z[1] = z[2] = 0; }
    void set(double t, double m, double l, double fs) {
        t = std::clamp(t, 0.0, 1.0); m = std::clamp(m, 0.0, 1.0); l = std::clamp(l, 0.0, 1.0);
        const double sb[4] = {0.0,
            0.02247 * l + 0.00111175 * m + 0.0001034 * t,
            1.23585e-5 * l * m + 2.95724e-6 * l + 1.30801e-7 * m + 1.501368e-7 * t,
            l * (1.438811e-9 * m + 1.6515048e-9 * t)};
        const double sa[4] = {1.0,
            0.02247 * l + 0.00111175 * m + 0.0015554,
            1.23585e-5 * l * m + 1.892924e-5 * l + 1.30801e-7 * m + 1.501368e-7,
            l * (1.438811e-9 * m + 1.6515048e-9)};
        // s = c (1 - z^-1)/(1 + z^-1); multiply through by (1 + z^-1)^3.
        const double c = 2.0 * fs;
        // (1-z)^k (1+z)^(3-k) coefficient table for k = 0..3
        static const double P[4][4] = {{1, 3, 3, 1}, {1, 1, -1, -1}, {1, -1, -1, 1}, {1, -3, 3, -1}};
        double B[4] = {0, 0, 0, 0}, A[4] = {0, 0, 0, 0};
        double ck = 1.0;
        for (int k = 0; k < 4; ++k) {
            for (int i = 0; i < 4; ++i) { B[i] += sb[k] * ck * P[k][i]; A[i] += sa[k] * ck * P[k][i]; }
            ck *= c;
        }
        for (int i = 0; i < 4; ++i) { b[i] = B[i] / A[0]; a[i] = A[i] / A[0]; }
    }
    inline float run(float xf) {  // transposed direct form II
        const double x = xf;
        const double y = b[0] * x + z[0];
        z[0] = b[1] * x - a[1] * y + z[1];
        z[1] = b[2] * x - a[2] * y + z[2];
        z[2] = b[3] * x - a[3] * y;
        return float(y);
    }
};

// Exponential parameter smoother (per sample).
struct Smooth {
    float y = 0, target = 0, k = 0.001f;
    void setTime(float ms, float fs) { k = 1.0f - std::exp(-1.0f / (0.001f * ms * fs)); }
    void snap(float v) { y = target = v; }
    inline float next() { y += k * (target - y); return y; }
    bool settled() const { return std::fabs(target - y) < 1e-5f; }
};

} // namespace zdsp
