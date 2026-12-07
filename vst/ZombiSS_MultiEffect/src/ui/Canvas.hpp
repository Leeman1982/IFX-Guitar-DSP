// Tiny software rasteriser: anti-aliased signed-distance shapes, noise, text.
// Coordinates are logical pixels; the canvas renders them at `scale`.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>

namespace zui {

struct V2 { float x = 0, y = 0; };
inline V2 operator+(V2 a, V2 b) { return {a.x + b.x, a.y + b.y}; }
inline V2 operator-(V2 a, V2 b) { return {a.x - b.x, a.y - b.y}; }
inline V2 operator*(V2 a, float s) { return {a.x * s, a.y * s}; }
inline float dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }
inline float len(V2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
inline float smooth(float e0, float e1, float x) { float t = clamp01((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }

struct Col {
    float r = 0, g = 0, b = 0, a = 1;
    Col() = default;
    constexpr Col(float R, float G, float B, float A = 1) : r(R), g(G), b(B), a(A) {}
    static Col hex(uint32_t v, float a = 1) { return {((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f, a}; }
    Col operator*(float s) const { return {r * s, g * s, b * s, a}; }
    Col withA(float A) const { return {r, g, b, A}; }
};
inline Col mix(Col a, Col b, float t) { return {mixf(a.r, b.r, t), mixf(a.g, b.g, t), mixf(a.b, b.b, t), mixf(a.a, b.a, t)}; }

// ------------------------------------------------------------------ noise
inline uint32_t hash2(int x, int y, uint32_t seed) {
    uint32_t h = uint32_t(x) * 0x8da6b343u ^ uint32_t(y) * 0xd8163841u ^ seed * 0xcb1ab31fu;
    h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; return h;
}
inline float rnd2(int x, int y, uint32_t s) { return (hash2(x, y, s) & 0xffffff) / float(0xffffff); }
inline float vnoise(float x, float y, uint32_t s) {
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    float fx = x - ix, fy = y - iy; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    const float a = rnd2(ix, iy, s), b = rnd2(ix + 1, iy, s), c = rnd2(ix, iy + 1, s), d = rnd2(ix + 1, iy + 1, s);
    return mixf(mixf(a, b, fx), mixf(c, d, fx), fy);
}
inline float fbm(float x, float y, uint32_t s, int oct = 5) {
    float v = 0, amp = 0.5f, norm = 0;
    for (int i = 0; i < oct; ++i) { v += amp * vnoise(x, y, s + i * 101); norm += amp; x *= 2.03f; y *= 2.03f; amp *= 0.5f; }
    return v / norm;
}
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed * 2654435761u + 1) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float f() { return (next() & 0xffffff) / float(0xffffff); }
    float range(float a, float b) { return a + (b - a) * f(); }
};

// ------------------------------------------------------------------ SDFs (negative inside)
inline float sdCircle(V2 p, float r) { return len(p) - r; }
inline float sdRoundRect(V2 p, float hw, float hh, float r) {
    const float qx = std::fabs(p.x) - hw + r, qy = std::fabs(p.y) - hh + r;
    const float ox = std::max(qx, 0.f), oy = std::max(qy, 0.f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.f) - r;
}
inline float sdSegment(V2 p, V2 a, V2 b, float r) {
    const V2 pa = p - a, ba = b - a;
    const float h = clamp01(dot(pa, ba) / std::max(1e-9f, dot(ba, ba)));
    return len(pa - ba * h) - r;
}
inline float sdPolygon(V2 p, const V2* v, int n) {
    float d = dot(p - v[0], p - v[0]); float s = 1;
    for (int i = 0, j = n - 1; i < n; j = i, i++) {
        const V2 e = v[j] - v[i], w = p - v[i];
        const V2 b = w - e * clamp01(dot(w, e) / dot(e, e));
        d = std::min(d, dot(b, b));
        const bool c1 = p.y >= v[i].y, c2 = p.y < v[j].y, c3 = e.x * w.y > e.y * w.x;
        if ((c1 && c2 && c3) || (!c1 && !c2 && !c3)) s *= -1;
    }
    return s * std::sqrt(d);
}

// ------------------------------------------------------------------ transform
struct Xf {
    float cx = 0, cy = 0, c = 1, s = 0;
    static Xf at(float x, float y, float deg = 0) { Xf t; t.cx = x; t.cy = y; t.c = std::cos(deg * 0.0174532925f); t.s = std::sin(deg * 0.0174532925f); return t; }
    V2 toWorld(V2 p) const { return {cx + p.x * c - p.y * s, cy + p.x * s + p.y * c}; }
    V2 toLocal(V2 w) const { const float dx = w.x - cx, dy = w.y - cy; return {dx * c + dy * s, -dx * s + dy * c}; }
    Xf then(float x, float y, float deg = 0) const {  // child transform in local space
        Xf t; const V2 o = toWorld({x, y}); t.cx = o.x; t.cy = o.y;
        const float cc = std::cos(deg * 0.0174532925f), ss = std::sin(deg * 0.0174532925f);
        t.c = c * cc - s * ss; t.s = s * cc + c * ss; return t;
    }
};

struct IRect { int x0 = 0, y0 = 0, x1 = 0, y1 = 0; bool empty() const { return x1 <= x0 || y1 <= y0; } };
inline IRect unite(IRect a, IRect b) { if (a.empty()) return b; if (b.empty()) return a; return {std::min(a.x0, b.x0), std::min(a.y0, b.y0), std::max(a.x1, b.x1), std::max(a.y1, b.y1)}; }
inline IRect intersect(IRect a, IRect b) { return {std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1)}; }

// ------------------------------------------------------------------ font
struct GlyphInfo { float adv; int l, t, w, h, off; };
struct FontInfo { const GlyphInfo* g; const unsigned char* rle; int asc, desc; };
#include "FontData.inc"
enum FontId { Black = 0, Bold = 1, Italic = 2, Mono = 3 };

class Fonts {
    struct G { int w = 0, h = 0; std::vector<float> sat; };  // (w+1)*(h+1) summed area
    std::vector<G> g[4];
public:
    Fonts() {
        for (int f = 0; f < 4; ++f) {
            g[f].resize(95);
            for (int i = 0; i < 95; ++i) {
                const GlyphInfo& gi = kFonts[f].g[i]; G& o = g[f][i]; o.w = gi.w; o.h = gi.h;
                if (!gi.w || !gi.h) continue;
                std::vector<uint8_t> a(size_t(gi.w) * gi.h);
                const unsigned char* p = kFonts[f].rle + gi.off; size_t k = 0;
                while (k < a.size()) { int n = *p++; uint8_t v = *p++; while (n-- && k < a.size()) a[k++] = v; }
                o.sat.assign(size_t(gi.w + 1) * (gi.h + 1), 0.f);
                for (int y = 0; y < gi.h; ++y) {
                    float row = 0;
                    for (int x = 0; x < gi.w; ++x) {
                        row += a[size_t(y) * gi.w + x] / 255.f;
                        o.sat[size_t(y + 1) * (gi.w + 1) + x + 1] = o.sat[size_t(y) * (gi.w + 1) + x + 1] + row;
                    }
                }
            }
        }
    }
    static const GlyphInfo& info(int f, char c) { int i = (unsigned char)c - 32; if (i < 0 || i >= 95) i = 0; return kFonts[f].g[i]; }
    // bilinear lookup into the SAT (coords in glyph pixels)
    float satAt(const G& o, float x, float y) const {
        x = std::clamp(x, 0.f, float(o.w)); y = std::clamp(y, 0.f, float(o.h));
        const int ix = std::min(int(x), o.w - 1), iy = std::min(int(y), o.h - 1);
        const float fx = x - ix, fy = y - iy; const int W = o.w + 1;
        const float* s = o.sat.data();
        const float a = s[iy * W + ix], b = s[iy * W + ix + 1], c = s[(iy + 1) * W + ix], d = s[(iy + 1) * W + ix + 1];
        return mixf(mixf(a, b, fx), mixf(c, d, fx), fy);
    }
    // coverage of the box [x0,x1]x[y0,y1] in glyph pixel space
    float cover(int f, char c, float x0, float y0, float x1, float y1) const {
        int i = (unsigned char)c - 32; if (i < 0 || i >= 95) return 0;
        const G& o = g[f][i]; if (o.sat.empty()) return 0;
        const float area = (x1 - x0) * (y1 - y0);
        const float v = satAt(o, x1, y1) - satAt(o, x0, y1) - satAt(o, x1, y0) + satAt(o, x0, y0);
        return clamp01(v / area);
    }
    static float width(int f, const char* s, float size, float tracking = 0) {
        float w = 0; int n = 0;
        for (; *s; ++s, ++n) w += info(f, *s).adv;
        return w * size / kFontEm + tracking * size * std::max(0, n - 1);
    }
};
inline const Fonts& fonts() { static const Fonts f; return f; }

// ------------------------------------------------------------------ canvas
class Canvas {
public:
    // W,H: full device size. The float buffer only backs the region [ox,oy,bw,bh],
    // so threads can paint bands and redraws only need a small scratch area.
    int W = 0, H = 0; float scale = 1;
    int ox = 0, oy = 0, bw = 0, bh = 0;
    std::vector<float> px;  // RGB float, region only
    IRect clip;
    static int devSize(int logical, float sc) { return int(std::lround(logical * sc)); }
    void resize(int lw, int lh, float sc) { scale = sc; W = devSize(lw, sc); H = devSize(lh, sc); setRegion({0, 0, W, H}); }
    void setRegion(IRect r) {
        r = intersect(r, {0, 0, W, H});
        ox = r.x0; oy = r.y0; bw = std::max(0, r.x1 - r.x0); bh = std::max(0, r.y1 - r.y0);
        px.assign(size_t(bw) * bh * 3, 0.f); clip = {ox, oy, ox + bw, oy + bh};
    }
    IRect region() const { return {ox, oy, ox + bw, oy + bh}; }
    void resetClip() { clip = region(); }
    float* at(int i, int j) { return &px[(size_t(j - oy) * bw + (i - ox)) * 3]; }
    IRect toPixels(float x0, float y0, float x1, float y1) const {
        return {int(std::floor(x0 * scale)) - 1, int(std::floor(y0 * scale)) - 1, int(std::ceil(x1 * scale)) + 2, int(std::ceil(y1 * scale)) + 2};
    }
    // bounds of a local rect after transform, in device pixels, clipped
    IRect bounds(const Xf& T, float lx0, float ly0, float lx1, float ly1) const {
        float mnx = 1e9f, mny = 1e9f, mxx = -1e9f, mxy = -1e9f;
        const V2 cs[4] = {{lx0, ly0}, {lx1, ly0}, {lx0, ly1}, {lx1, ly1}};
        for (auto c : cs) { V2 w = T.toWorld(c); mnx = std::min(mnx, w.x); mny = std::min(mny, w.y); mxx = std::max(mxx, w.x); mxy = std::max(mxy, w.y); }
        return intersect(toPixels(mnx, mny, mxx, mxy), clip);
    }
    inline void blend(int i, int j, const Col& c, float a) {
        if (a <= 0.f) return;
        float* d = at(i, j);
        d[0] += (c.r - d[0]) * a; d[1] += (c.g - d[1]) * a; d[2] += (c.b - d[2]) * a;
    }
    inline void add(int i, int j, const Col& c, float a) {
        float* d = at(i, j);
        d[0] += c.r * a; d[1] += c.g * a; d[2] += c.b * a;
    }
    // Generic shape: dist(local)->logical distance, shade(local, d)->Col (alpha = opacity)
    template <class D, class S>
    void shape(const Xf& T, float lx0, float ly0, float lx1, float ly1, D dist, S shade, float soft = 0, bool additive = false) {
        const IRect r = bounds(T, lx0 - soft, ly0 - soft, lx1 + soft, ly1 + soft);
        const float inv = 1.f / scale, aa = std::max(inv, soft);
        for (int j = r.y0; j < r.y1; ++j)
            for (int i = r.x0; i < r.x1; ++i) {
                const V2 p = T.toLocal({(i + 0.5f) * inv, (j + 0.5f) * inv});
                const float d = dist(p);
                if (d > aa) continue;
                const float cov = soft > 0 ? smooth(soft, -soft, d) : clamp01(0.5f - d * scale);
                if (cov <= 0) continue;
                const Col c = shade(p, d);
                if (additive) add(i, j, c, cov * c.a); else blend(i, j, c, cov * c.a);
            }
    }
    // per-pixel full-rect painter (backgrounds); f(x,y logical) -> Col
    template <class F> void fill(F f) {
        const float inv = 1.f / scale;
        for (int j = clip.y0; j < clip.y1; ++j)
            for (int i = clip.x0; i < clip.x1; ++i) {
                const Col c = f((i + 0.5f) * inv, (j + 0.5f) * inv);
                blend(i, j, c, c.a);
            }
    }
    // text: (x,y) = baseline start in local space of T. align: 0 left, 0.5 center, 1 right
    void text(const Xf& T, float x, float y, float size, int font, const char* s, Col col, float align = 0.f, float tracking = 0.f) {
        const Fonts& F = fonts();
        const float k = size / kFontEm;
        float pen = x - Fonts::width(font, s, size, tracking) * align;
        const float foot = 1.f / (scale * k);  // one device pixel in glyph space
        for (const char* c = s; *c; ++c) {
            const GlyphInfo& g = Fonts::info(font, *c);
            if (g.w && g.h) {
                const float gx0 = pen + g.l * k, gy0 = y + g.t * k;
                const float gx1 = gx0 + g.w * k, gy1 = gy0 + g.h * k;
                const char ch = *c;
                const IRect r = bounds(T, gx0, gy0, gx1, gy1);
                const float inv = 1.f / scale;
                for (int j = r.y0; j < r.y1; ++j)
                    for (int i = r.x0; i < r.x1; ++i) {
                        const V2 p = T.toLocal({(i + 0.5f) * inv, (j + 0.5f) * inv});
                        const float u = (p.x - gx0) / k, v = (p.y - gy0) / k;
                        if (u < -foot || v < -foot || u > g.w + foot || v > g.h + foot) continue;
                        const float hf = std::max(0.5f * foot, 0.5f);
                        const float cv = F.cover(font, ch, u - hf, v - hf, u + hf, v + hf);
                        if (cv > 0) blend(i, j, col, cv * col.a);
                    }
            }
            pen += g.adv * k + tracking * size;
        }
    }
    // Unpack the region from a full-size 0x00RRGGBB image
    void loadFrom(const uint32_t* src) {
        for (int j = oy; j < oy + bh; ++j)
            for (int i = ox; i < ox + bw; ++i) {
                const uint32_t p = src[size_t(j) * W + i]; float* d = at(i, j);
                d[0] = ((p >> 16) & 255) / 255.f; d[1] = ((p >> 8) & 255) / 255.f; d[2] = (p & 255) / 255.f;
            }
    }
    // Pack the region into a full-size 0x00RRGGBB (Win32 BGRA little-endian) image, ordered dither
    void toBGRA(uint32_t* dst) {
        static const float bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        for (int j = oy; j < oy + bh; ++j)
            for (int i = ox; i < ox + bw; ++i) {
                const float* s = at(i, j);
                const float dth = (bayer[j & 3][i & 3] + 0.5f) / 16.f;
                auto q = [&](float v) { int x = int(clamp01(v) * 255.f + dth); return uint32_t(std::min(x, 255)); };
                dst[size_t(j) * W + i] = (q(s[0]) << 16) | (q(s[1]) << 8) | q(s[2]);
            }
    }
};

} // namespace zui
