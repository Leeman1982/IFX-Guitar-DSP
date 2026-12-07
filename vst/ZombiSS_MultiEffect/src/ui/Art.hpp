// Procedural art for the rehearsal-room floor: concrete, debris, cables, enclosures.
#pragma once
#include "Canvas.hpp"

namespace zui {

const V2 kLight = {-0.55f, -0.83f};  // light from top-left (screen space, y down)

// numerical gradient of any SDF
template <class D> inline V2 sdfNormal(D d, V2 p) {
    const float e = 0.5f;
    V2 n = {d({p.x + e, p.y}) - d({p.x - e, p.y}), d({p.x, p.y + e}) - d({p.x, p.y - e})};
    const float l = len(n); return l > 1e-6f ? n * (1.f / l) : V2{0, 0};
}
inline V2 rotV(V2 v, float c, float s) { return {v.x * c - v.y * s, v.x * s + v.y * c}; }

// ---------------------------------------------------------------- floor
struct Stain { V2 c; float r, dark; uint32_t seed; Col tint; };

inline void paintFloor(Canvas& cv, int LW, int LH, const std::vector<Stain>& stains) {
    cv.fill([&](float x, float y) {
        const float big = fbm(x / 210.f, y / 210.f, 11, 4);
        const float mid = fbm(x / 40.f, y / 40.f, 23, 4);
        const float grain = fbm(x / 3.2f, y / 3.2f, 37, 2);
        float v = 0.16f + 0.07f * (big - 0.5f) + 0.035f * (mid - 0.5f) + 0.05f * (grain - 0.5f);
        // aggregate speckles
        const int ix = int(x / 2.2f), iy = int(y / 2.2f);
        const float h = rnd2(ix, iy, 91);
        if (h > 0.985f) v += 0.05f; else if (h < 0.012f) v -= 0.04f;
        Col c(v * 1.02f, v * 0.98f, v * 0.92f);
        // spills and grime
        for (const Stain& s : stains) {
            const V2 d = {x - s.c.x, y - s.c.y};
            if (std::fabs(d.x) > s.r * 1.6f || std::fabs(d.y) > s.r * 1.6f) continue;
            const float rr = len(d) / s.r + (fbm(x / (s.r * 0.35f), y / (s.r * 0.35f), s.seed, 3) - 0.5f) * 0.7f;
            if (rr < 1.15f) {
                const float inside = smooth(1.02f, 0.92f, rr), rim = smooth(0.80f, 0.97f, rr) * smooth(1.08f, 0.99f, rr);
                const float k = inside * s.dark + rim * s.dark * 0.9f;
                c = mix(c, s.tint, clamp01(k));
            }
        }
        // light pool + vignette
        const float nx = (x - LW * 0.52f) / (LW * 0.62f), ny = (y - LH * 0.48f) / (LH * 0.62f);
        const float r2 = nx * nx + ny * ny;
        const float light = 0.62f + 0.55f * std::exp(-r2 * 1.6f);
        c.r *= light * 1.04f; c.g *= light; c.b *= light * 0.9f;
        c.a = 1; return c;
    });
}

inline void paintCrack(Canvas& cv, Rng& rng, V2 p, float ang, int steps) {
    const Xf I = Xf::at(0, 0);
    for (int i = 0; i < steps; ++i) {
        ang += rng.range(-0.5f, 0.5f);
        const V2 q = {p.x + std::cos(ang) * rng.range(5, 13), p.y + std::sin(ang) * rng.range(5, 13)};
        const float w = 0.45f + 0.5f * (1.f - float(i) / steps);
        const V2 a = p, b = q;
        cv.shape(I, std::min(a.x, b.x) - 3, std::min(a.y, b.y) - 3, std::max(a.x, b.x) + 3, std::max(a.y, b.y) + 3,
                 [&](V2 t) { return sdSegment(t, a + V2{0.6f, 0.6f}, b + V2{0.6f, 0.6f}, w * 0.9f); },
                 [&](V2, float) { return Col(0.3f, 0.29f, 0.27f, 0.25f); });
        cv.shape(I, std::min(a.x, b.x) - 3, std::min(a.y, b.y) - 3, std::max(a.x, b.x) + 3, std::max(a.y, b.y) + 3,
                 [&](V2 t) { return sdSegment(t, a, b, w); }, [&](V2, float) { return Col(0.03f, 0.03f, 0.03f, 0.75f); });
        if (rng.f() < 0.12f && steps - i > 4) { Rng r2(rng.next()); paintCrack(cv, r2, q, ang + rng.range(-1.2f, 1.2f), (steps - i) / 2); }
        p = q;
    }
}

// soft drop shadow of an arbitrary SDF
template <class D> inline void dropShadow(Canvas& cv, const Xf& T, float x0, float y0, float x1, float y1, D d, float off, float blur, float alpha) {
    const V2 o = {off * 0.55f, off};
    // shadow offset in world space -> local
    const V2 lo = {o.x * T.c + o.y * T.s, -o.x * T.s + o.y * T.c};
    cv.shape(T, x0 + lo.x, y0 + lo.y, x1 + lo.x, y1 + lo.y, [&](V2 p) { return d(p - lo); },
             [&](V2, float) { return Col(0.0f, 0.0f, 0.0f, alpha); }, blur);
}

// ---------------------------------------------------------------- debris
inline void paintButt(Canvas& cv, V2 at, float deg, float L, float bend, uint32_t seed) {
    const Xf T = Xf::at(at.x, at.y, deg);
    const float r = 5.3f, fl = L * 0.36f;  // filter length
    const V2 a = {-L * 0.5f, 0}, m = {L * 0.5f - L * 0.45f, 0}, b = {L * 0.5f, bend};
    auto D = [&](V2 p) { return std::min(sdSegment(p, a, m, r), sdSegment(p, m, b, r * 0.92f)); };
    dropShadow(cv, T, -L * 0.6f, -10, L * 0.6f, 12 + bend, D, 2.5f, 3.f, 0.55f);
    cv.shape(T, -L * 0.6f, -9, L * 0.6f, 10 + std::fabs(bend), D, [&](V2 p, float) {
        const float u = (p.x + L * 0.5f);
        // cylinder shading across the width
        const V2 axis = p.x < m.x ? V2{1, 0} : V2{(b.x - m.x), (b.y - m.y)};
        const float al = len(axis); const V2 n = {-axis.y / al, axis.x / al};
        const V2 base = p.x < m.x ? a : m;
        const float side = dot(p - base, n) / r;
        const float cyl = std::sqrt(std::max(0.f, 1.f - side * side));
        const float lit = 0.55f + 0.45f * cyl - 0.25f * side;
        Col c;
        if (u < fl) {
            const float sp = rnd2(int(p.x * 1.3f), int(p.y * 1.3f), seed);
            c = Col(0.80f, 0.55f, 0.27f) * (0.85f + 0.25f * sp);
            if (std::fabs(u - fl + 1.0f) < 0.9f) c = Col(0.90f, 0.82f, 0.55f);  // gold band
        } else {
            c = Col(0.87f, 0.85f, 0.79f);
            const float burnt = L - u;
            if (burnt < 6.f) c = mix(Col(0.08f, 0.07f, 0.06f), Col(0.45f, 0.43f, 0.40f), fbm(p.x, p.y, seed + 3, 2));
            else if (burnt < 9.f) c = mix(c, Col(0.55f, 0.42f, 0.25f), (9.f - burnt) / 3.f);
            c = c * (0.93f + 0.07f * vnoise(p.x * 0.5f, p.y * 2.f, seed));
        }
        c = c * lit;
        // dirt
        const float dirt = fbm(p.x * 0.2f, p.y * 0.2f, seed + 9, 3);
        c = mix(c, Col(0.2f, 0.17f, 0.12f), clamp01((dirt - 0.55f) * 1.4f));
        return c;
    });
}

inline void paintAsh(Canvas& cv, V2 at, float r, uint32_t seed) {
    const Xf I = Xf::at(at.x, at.y);
    cv.shape(I, -r, -r, r, r, [&](V2 p) { return len(p) - r * (0.55f + 0.5f * fbm(p.x * 0.08f + 3, p.y * 0.08f, seed, 3)); },
             [&](V2 p, float) { const float n = fbm(p.x * 0.4f, p.y * 0.4f, seed + 1, 3); return Col(0.42f, 0.41f, 0.39f, 0.35f * n); }, 4.f);
}

inline void paintPick(Canvas& cv, V2 at, float deg, Col col) {
    const Xf T = Xf::at(at.x, at.y, deg);
    // classic 351-ish shape: fat rounded shoulders, rounded tip
    const V2 v[3] = {{0, 11}, {-9.5f, -7}, {9.5f, -7}};
    auto D = [&](V2 p) { return std::min(sdPolygon(p, v, 3) - 7.5f, sdCircle(p - V2{0, -6}, 15.5f)); };
    dropShadow(cv, T, -20, -15, 20, 22, D, 2.f, 2.5f, 0.5f);
    cv.shape(T, -20, -15, 20, 22, D, [&](V2 p, float d) {
        const float sheen = 0.85f + 0.3f * clamp01(-(p.x * kLight.x + p.y * kLight.y) / 20.f);
        Col c = col * sheen;
        if (d > -1.2f) c = c * 1.15f;
        return c;
    });
    cv.text(T, 0, -2, 7, Bold, ".73", Col(0.1f, 0.1f, 0.1f, 0.55f), 0.5f);
}

// coiled snapped string
inline void paintString(Canvas& cv, V2 at, float scale, uint32_t seed) {
    const Xf I = Xf::at(0, 0);
    Rng rng(seed);
    V2 prev = at; float a = 0;
    const int N = 160;
    for (int i = 1; i <= N; ++i) {
        const float t = float(i) / N;
        a += 0.13f + 0.02f * std::sin(t * 9.f);
        const float rad = scale * (10.f + 26.f * t) * (0.9f + 0.1f * std::sin(t * 23.f));
        const V2 p = {at.x + std::cos(a) * rad + t * 40.f * scale, at.y + std::sin(a) * rad * 0.62f};
        const V2 p0 = prev;
        auto D = [&](V2 q) { return sdSegment(q, p0, p, 0.8f); };
        const float x0 = std::min(p0.x, p.x) - 3, x1 = std::max(p0.x, p.x) + 3, y0 = std::min(p0.y, p.y) - 3, y1 = std::max(p0.y, p.y) + 3;
        cv.shape(I, x0, y0, x1 + 2, y1 + 2, [&](V2 q) { return sdSegment(q, p0 + V2{1, 1.5f}, p + V2{1, 1.5f}, 1.0f); }, [](V2, float) { return Col(0, 0, 0, 0.35f); }, 1.2f);
        const V2 dir = p - p0; const float dl = std::max(1e-4f, len(dir));
        const float lit = 0.45f + 0.55f * std::fabs(dir.x / dl * 0.7f - dir.y / dl * 0.7f);
        cv.shape(I, x0, y0, x1, y1, D, [&](V2, float) { return Col(0.72f, 0.70f, 0.66f) * lit; });
        prev = p;
    }
    // ball end
    const Xf B = Xf::at(prev.x, prev.y);
    cv.shape(B, -4, -4, 4, 4, [](V2 p) { return len(p) - 2.6f; }, [](V2 p, float) { return Col(0.78f, 0.6f, 0.25f) * (1.1f - 0.12f * (p.x + p.y)); });
    (void)rng;
}

// beer can lying on its side (axis along local x), length ~190 px at board scale
inline void paintCanSide(Canvas& cv, V2 at, float deg, float crush, uint32_t seed, Col band, const char* brand) {
    const Xf T = Xf::at(at.x, at.y, deg);
    const float L = 190, R = 52;
    Rng rng(seed);
    // silhouette: body + tapered neck at +x end, crushed in the middle
    auto halfW = [&](float x) {
        float w = R;
        if (x > L * 0.5f - 16) w -= (x - (L * 0.5f - 16)) * 0.42f;         // neck
        const float c = std::exp(-((x + 8) * (x + 8)) / 900.f) * crush;      // crush waist
        w -= c * 16.f * (0.7f + 0.3f * std::sin(x * 0.35f));
        return w;
    };
    auto D = [&](V2 p) {
        const float hx = std::fabs(p.x) - L * 0.5f;
        const float hy = std::fabs(p.y) - halfW(p.x);
        return std::max(hx, hy) + 0.0f;
    };
    dropShadow(cv, T, -L * 0.5f - 6, -R - 6, L * 0.5f + 6, R + 6, [&](V2 p) { return D(p) - 2; }, 6.f, 8.f, 0.6f);
    cv.shape(T, -L * 0.5f - 2, -R - 2, L * 0.5f + 2, R + 2, D, [&](V2 p, float) {
        const float w = halfW(p.x);
        const float side = clamp01((p.y / w) * 0.5f + 0.5f) * 2.f - 1.f;
        const float cyl = std::sqrt(std::max(0.f, 1.f - side * side));
        // anisotropic metal highlight band running along the can
        const float spec = std::exp(-std::pow((side + 0.45f) * 4.5f, 2.f)) * 0.8f + std::exp(-std::pow((side - 0.55f) * 7.f, 2.f)) * 0.25f;
        const float crushK = crush * std::exp(-((p.x + 8) * (p.x + 8)) / 1400.f);
        const float folds = crushK * std::sin(p.x * 0.42f + side * 3.f) * 0.35f;
        const float lit = clamp01(0.35f + 0.55f * cyl + folds);
        Col c;
        const float u = p.x + L * 0.5f;
        if (u < 7 || u > L - 22) {  // aluminium ends / neck
            c = Col(0.62f, 0.63f, 0.64f) * lit;
            if (u < 3 || (u > L - 22 && u < L - 18)) c = c * 0.55f;
        } else {
            c = Col(0.86f, 0.84f, 0.78f);                 // cream base
            if (std::fabs(side) < 0.32f) c = band;         // label band
            if (std::fabs(std::fabs(side) - 0.36f) < 0.03f) c = Col(0.80f, 0.65f, 0.25f);  // gold pinstripe
            c = c * lit;
        }
        c.r += spec; c.g += spec; c.b += spec * 1.05f;
        // dents, scuffs and dirt
        const float scuff = fbm(p.x * 0.09f, p.y * 0.09f, seed + 5, 4);
        c = mix(c, Col(0.55f, 0.55f, 0.55f) * lit, clamp01((scuff - 0.68f) * 3.f));
        const float grime = fbm(p.x * 0.03f, p.y * 0.03f, seed + 8, 3);
        c = c * (0.82f + 0.25f * grime);
        return c;
    });
    // brand along the band
    cv.text(T, -6, 7, 19, Black, brand, Col(0.95f, 0.92f, 0.85f, 0.85f), 0.5f, 0.06f);
    cv.text(T, -6, 21, 8, Bold, "STRONG BEER  8.6%", Col(0.95f, 0.92f, 0.85f, 0.6f), 0.5f, 0.2f);
    // spilled puddle sheen at the open end
    const V2 mouth = T.toWorld({L * 0.5f + 6, 6});
    const Xf P = Xf::at(mouth.x, mouth.y, deg);
    cv.shape(P, 0, -40, 90, 40, [&](V2 p) { return len({(p.x - 34) / 1.6f, p.y}) - 22 - 8 * fbm(p.x * 0.05f, p.y * 0.05f, seed + 2, 3); },
             [&](V2, float d) { const float rim = smooth(-6, 0, d); return Col(0.12f + 0.05f * rim, 0.10f + 0.03f * rim, 0.05f, 0.55f + 0.2f * rim); }, 2.f);
    (void)rng;
}

// standing can seen from above
inline void paintCanTop(Canvas& cv, V2 at, float deg, uint32_t seed) {
    const Xf T = Xf::at(at.x, at.y, deg);
    const float R = 52;
    dropShadow(cv, T, -R - 4, -R - 4, R + 4, R + 4, [&](V2 p) { return len(p) - R; }, 9.f, 10.f, 0.65f);
    cv.shape(T, -R - 2, -R - 2, R + 2, R + 2, [&](V2 p) { return len(p) - R; }, [&](V2 p, float) {
        const float r = len(p) / R;
        const float ang = std::atan2(p.y, p.x);
        // concentric machined metal: rim, groove, lid
        float v;
        if (r > 0.93f) v = 0.75f + 0.2f * std::cos(ang - 3.9f);               // rolled rim
        else if (r > 0.86f) v = 0.35f + 0.1f * std::cos(ang - 3.9f);          // countersink groove
        else v = 0.58f + 0.08f * std::cos(ang * 2.f) + 0.04f * std::sin(r * 60.f);
        v += 0.06f * (vnoise(r * 80.f, ang * 3.f, seed) - 0.5f);
        Col c(v * 0.98f, v, v * 1.03f);
        const float grime = fbm(p.x * 0.06f, p.y * 0.06f, seed + 3, 3);
        return c * (0.85f + 0.2f * grime);
    });
    // drinking opening (keyhole) and tab
    auto hole = [&](V2 p) { const V2 v[4] = {{-13, -30}, {13, -30}, {9, -12}, {-9, -12}}; return sdPolygon(p, v, 4) - 4; };
    cv.shape(T, -20, -38, 20, -5, hole, [&](V2, float d) { return Col(0.03f, 0.03f, 0.02f) * (1.f + 2.f * smooth(-3, 0, d)); });
    auto tab = [&](V2 p) { return std::max(sdRoundRect(p - V2{0, 2}, 11, 18, 9), -sdRoundRect(p - V2{0, 8}, 5, 6, 4)); };
    dropShadow(cv, T, -14, -18, 14, 24, tab, 2.f, 2.f, 0.5f);
    cv.shape(T, -14, -18, 14, 24, tab, [&](V2 p, float d) { const float v = 0.62f + 0.004f * (-p.x - p.y) + 0.25f * smooth(-2, 0, d); return Col(v, v, v * 1.02f); });
    cv.shape(T, -4, -4, 4, 4, [](V2 p) { return len(p) - 2.5f; }, [](V2, float) { return Col(0.4f, 0.4f, 0.41f); });
}

// gaffer / duct tape strip, torn ends
inline void paintTape(Canvas& cv, V2 at, float deg, float L, float W, Col base, uint32_t seed, float alpha = 1.f) {
    const Xf T = Xf::at(at.x, at.y, deg);
    auto D = [&](V2 p) {
        const float tear = (vnoise(p.y * 0.9f, std::signbit(p.x) ? 3.f : 7.f, seed) - 0.5f) * 5.f;
        return std::max(std::fabs(p.x) - L * 0.5f + tear, std::fabs(p.y) - W * 0.5f);
    };
    dropShadow(cv, T, -L * 0.5f - 4, -W * 0.5f - 4, L * 0.5f + 4, W * 0.5f + 4, D, 1.5f, 2.f, 0.35f * alpha);
    cv.shape(T, -L * 0.5f - 4, -W * 0.5f - 4, L * 0.5f + 4, W * 0.5f + 4, D, [&](V2 p, float d) {
        const float weave = 0.5f + 0.25f * std::sin(p.x * 2.2f) * std::sin(p.y * 2.2f);
        const float n = fbm(p.x * 0.12f, p.y * 0.12f, seed, 3);
        Col c = base * (0.9f + 0.12f * weave + 0.15f * (n - 0.5f));
        c = c * (1.0f + 0.12f * smooth(-2.f, 0.f, d));          // lifted edge catches light
        const float wr = fbm(p.x * 0.05f + 9, p.y * 0.3f, seed + 4, 3);  // creases
        c = c * (0.92f + 0.16f * wr);
        c.a = alpha;
        return c;
    });
}

// ---------------------------------------------------------------- cables
struct Cable {
    std::vector<V2> pts; float r = 4.5f; Col col = Col(0.10f, 0.10f, 0.105f);
};
inline std::vector<V2> bezier(V2 a, V2 b, V2 c, V2 d, int n) {
    std::vector<V2> o;
    for (int i = 0; i <= n; ++i) {
        const float t = float(i) / n, u = 1 - t;
        o.push_back(a * (u * u * u) + b * (3 * u * u * t) + c * (3 * u * t * t) + d * (t * t * t));
    }
    return o;
}
inline void paintCable(Canvas& cv, const Cable& cb) {
    const Xf I = Xf::at(0, 0);
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = 1; i < cb.pts.size(); ++i) {
            const V2 a = cb.pts[i - 1], b = cb.pts[i];
            const float r = cb.r;
            const float x0 = std::min(a.x, b.x) - r - 8, y0 = std::min(a.y, b.y) - r - 8, x1 = std::max(a.x, b.x) + r + 8, y1 = std::max(a.y, b.y) + r + 8;
            if (pass == 0) {
                const V2 o = {r * 0.5f, r * 0.9f};
                cv.shape(I, x0, y0, x1, y1, [&](V2 p) { return sdSegment(p, a + o, b + o, r * 0.9f); }, [](V2, float) { return Col(0, 0, 0, 0.22f); }, r * 0.9f);
                continue;
            }
            const V2 dir = b - a; const float dl = std::max(1e-4f, len(dir));
            const V2 n = {-dir.y / dl, dir.x / dl};
            cv.shape(I, x0, y0, x1, y1, [&](V2 p) { return sdSegment(p, a, b, r); }, [&](V2 p, float) {
                // signed position across the cable
                const float s = std::clamp(dot(p - a, n) / r, -1.f, 1.f);
                const float facing = n.x * kLight.x + n.y * kLight.y;  // which side faces light
                const float spec = std::exp(-std::pow((s + 0.45f * (facing > 0 ? 1.f : -1.f)) * 3.2f, 2.f)) * 0.30f;
                const float lit = 0.6f + 0.4f * std::sqrt(std::max(0.f, 1.f - s * s));
                Col c = cb.col * lit; c.r += spec; c.g += spec; c.b += spec;
                return c;
            });
        }
}
// right-angle pancake plug sticking out of a jack. dir: +1 points right, -1 left (world, unrotated pedal side)
inline void paintPlug(Canvas& cv, const Xf& T, V2 local, float dir) {
    const Xf P = T.then(local.x, local.y);
    auto D = [&](V2 p) { return sdRoundRect(p - V2{dir * 8.f, 0}, 9, 9, 3.5f); };
    dropShadow(cv, P, -26, -14, 26, 14, D, 3.f, 3.5f, 0.55f);
    cv.shape(P, -26, -12, 26, 12, D, [&](V2 p, float d) {
        const float v = 0.13f + 0.08f * smooth(-3, 0, d) * clamp01(-p.y / 9.f + 0.3f) + 0.03f * fbm(p.x * 0.3f, p.y * 0.3f, 4, 2);
        return Col(v, v, v * 1.05f);
    });
    // metal collar
    cv.shape(P, -6, -9, 6, 9, [&](V2 p) { return sdRoundRect(p - V2{dir * 1.5f, 0}, 2.2f, 7, 1); },
             [&](V2 p, float) { const float v = 0.55f + 0.25f * (-p.y / 7.f); return Col(v, v * 0.98f, v * 0.92f); });
}

} // namespace zui
