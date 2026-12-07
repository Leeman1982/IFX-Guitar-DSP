// Polyphase IIR half-band resamplers (elliptic, allpass-pair structure).
// Coefficient design follows Laurent de Soras' published method (HIIR, WTFPL).
// IIR keeps the added delay to a few samples instead of the 30+ of a
// linear-phase FIR, which is the point: the guitarist hears less latency.
#pragma once
#include <cmath>
#include <vector>
#include <array>

namespace zdsp {

inline std::vector<double> designHalfband(double attenuationDb, double transition) {
    const double pi = 3.14159265358979323846;
    double k = std::tan((1.0 - transition * 2.0) * pi / 4.0);
    k *= k;
    const double kksqrt = std::pow(1.0 - k * k, 0.25);
    const double e = 0.5 * (1.0 - kksqrt) / (1.0 + kksqrt);
    const double e2 = e * e, e4 = e2 * e2;
    const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
    const double ap2 = std::pow(10.0, -attenuationDb / 10.0);
    const double a = ap2 / (1.0 - ap2);
    int order = int(std::ceil(std::log(a * a / 16.0) / std::log(q)));
    if ((order & 1) == 0) ++order;
    if (order == 1) order = 3;
    const int n = (order - 1) / 2;
    std::vector<double> c(n);
    for (int idx = 0; idx < n; ++idx) {
        const int cc = idx + 1;
        double num = 0, den = 0, r;
        int i = 0, j = 1;
        do { r = std::pow(q, double(i * (i + 1))); num += r * std::sin((i * 2 + 1) * cc * pi / order) * j; j = -j; ++i; } while (std::fabs(r) > 1e-100);
        i = 1; j = -1;
        do { r = std::pow(q, double(i * i)); den += r * std::cos(i * 2 * cc * pi / order) * j; j = -j; ++i; } while (std::fabs(r) > 1e-100);
        num *= std::pow(q, 0.25);
        den += 0.5;
        const double ww = num / den, wwsq = ww * ww;
        const double x = std::sqrt((1.0 - wwsq * k) * (1.0 - wwsq / k)) / (1.0 + wwsq);
        c[idx] = (1.0 - x) / (1.0 + x);
    }
    return c;
}

// One allpass branch: cascade of first-order sections H(z)=(c+z^-1)/(1+c z^-1)
struct AllpassChain {
    static constexpr int kMax = 12;
    int n = 0;
    std::array<float, kMax> c{}, x1{}, y1{};
    void reset() { x1.fill(0); y1.fill(0); }
    inline float run(float x) {
        for (int i = 0; i < n; ++i) {
            const float y = c[i] * (x - y1[i]) + x1[i];
            x1[i] = x; y1[i] = y; x = y;
        }
        return x;
    }
};

struct HalfbandPair {
    AllpassChain a, b;  // a: even coefficients, b: odd coefficients
    void design(double attDb, double tb) {
        auto c = designHalfband(attDb, tb);
        a.n = b.n = 0;
        for (size_t i = 0; i < c.size(); ++i) {
            if (i & 1) b.c[b.n++] = float(c[i]); else a.c[a.n++] = float(c[i]);
        }
    }
    void reset() { a.reset(); b.reset(); }
};

// 2x up: one input sample -> two output samples
struct Up2 : HalfbandPair {
    inline void process(float x, float& o0, float& o1) { o0 = a.run(x); o1 = b.run(x); }
};
// 2x down: two input samples -> one output sample
struct Down2 : HalfbandPair {
    inline float process(float i0, float i1) { return 0.5f * (a.run(i1) + b.run(i0)); }
};

// Oversampling by 2, 4 or 8 (cascade of 2x stages).
// The host-rate stage carries the steep part (flat to 20 kHz at 44.1 kHz);
// the later stages have lots of room and need few coefficients.
class Oversampler {
    static constexpr int kStages = 3;
    Up2 u[kStages]; Down2 d[kStages];
    int stages = 0;
public:
    static constexpr int kMaxFactor = 1 << kStages;
    int factor = 1;
    void prepare(double hostRate) {
        stages = hostRate <= 52000.0 ? 3 : hostRate <= 104000.0 ? 2 : hostRate <= 208000.0 ? 1 : 0;
        factor = 1 << stages;
        const double tb[kStages] = {0.035, 0.20, 0.30};
        const double att[kStages] = {100.0, 95.0, 90.0};
        for (int s = 0; s < kStages; ++s) { u[s].design(att[s], tb[s]); d[s].design(att[s], tb[s]); }
        reset();
    }
    void reset() { for (int s = 0; s < kStages; ++s) { u[s].reset(); d[s].reset(); } }
    // Expand one host sample into `factor` samples.
    inline void up(float x, float* out) {
        float tmp[kMaxFactor];
        out[0] = x;
        int n = 1;
        for (int s = 0; s < stages; ++s, n <<= 1) {   // samples must go through in time order
            for (int i = 0; i < n; ++i) tmp[i] = out[i];
            for (int i = 0; i < n; ++i) u[s].process(tmp[i], out[2 * i], out[2 * i + 1]);
        }
    }
    inline float down(float* buf) {   // destroys buf
        int n = factor;
        for (int s = stages - 1; s >= 0; --s) {
            n >>= 1;
            for (int i = 0; i < n; ++i) buf[i] = d[s].process(buf[2 * i], buf[2 * i + 1]);
        }
        return buf[0];
    }
};

} // namespace zdsp
