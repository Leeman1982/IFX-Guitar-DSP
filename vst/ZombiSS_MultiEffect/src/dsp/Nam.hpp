// Neural Amp Modeler (.nam) player for the ZOMBI SS rig.
//
// Clean implementation of the WaveNet inference that NeuralAmpModelerCore
// (MIT, Steven Atkinson) defines, written without Eigen so it stays small and
// portable. Supported:
//   - "WaveNet" files, format 0.5.x (A1: standard / lite / feather / nano) and
//     0.7.x (A2: per-layer kernel sizes, bottleneck, layer1x1, head conv)
//   - "SlimmableContainer" files (A2 Lite + Full in one file)
//   - activations Tanh, Hardtanh, ReLU, LeakyReLU, Sigmoid, SiLU, Softsign;
//     gating none / gated
// Not supported (load fails with a message): LSTM, ConvNet, Linear, FiLM,
// grouped convolutions, condition DSPs, post-stack heads, blended gating.
// Output is checked against NeuralAmpModelerCore by tools/nam_parity.cpp.
//
// Threading: NamModel::load*/prewarm allocate and must run off the audio
// thread. process() never allocates for blocks up to NamModel::kMaxBlock.
#pragma once
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif
#if defined(__SSE2__) || defined(_M_X64)
#include <xmmintrin.h>
#define ZNAM_SSE 1
#endif

namespace zdsp {
namespace nam {

// ------------------------------------------------------------------ tiny JSON
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false; double num = 0; std::string str;
    std::vector<Json> arr; std::vector<std::pair<std::string, Json>> obj;

    const Json* get(const char* key) const {
        if (type != Obj) return nullptr;
        for (auto& kv : obj) if (kv.first == key) return &kv.second;
        return nullptr;
    }
    bool isNull() const { return type == Null; }
    double numOr(const char* key, double def) const { auto* j = get(key); return j && j->type == Num ? j->num : def; }
    bool boolOr(const char* key, bool def) const { auto* j = get(key); return j && j->type == Bool ? j->b : def; }
    std::string strOr(const char* key, const char* def) const { auto* j = get(key); return j && j->type == Str ? j->str : def; }
};

class JsonParser {
    const char* p; const char* e; std::string err;
    void ws() { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p; }
    bool fail(const char* m) { if (err.empty()) err = m; return false; }
    bool lit(const char* s) { size_t n = std::strlen(s); if (size_t(e - p) < n || std::memcmp(p, s, n)) return false; p += n; return true; }
    static void utf8(std::string& o, uint32_t c) {
        if (c < 0x80) o += char(c);
        else if (c < 0x800) { o += char(0xC0 | (c >> 6)); o += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += char(0xE0 | (c >> 12)); o += char(0x80 | ((c >> 6) & 63)); o += char(0x80 | (c & 63)); }
        else { o += char(0xF0 | (c >> 18)); o += char(0x80 | ((c >> 12) & 63)); o += char(0x80 | ((c >> 6) & 63)); o += char(0x80 | (c & 63)); }
    }
    bool hex4(uint32_t& v) {
        if (e - p < 4) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) { char c = *p++; v <<= 4;
            if (c >= '0' && c <= '9') v |= uint32_t(c - '0'); else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10); else return false; }
        return true;
    }
    bool string(std::string& o) {
        if (p >= e || *p != '"') return fail("expected string");
        ++p;
        while (p < e && *p != '"') {
            if (*p == '\\') {
                if (++p >= e) return fail("bad escape");
                char c = *p++;
                switch (c) {
                case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break;
                case 'b': o += '\b'; break; case 'f': o += '\f'; break;
                case 'u': { uint32_t v; if (!hex4(v)) return fail("bad \\u");
                    if (v >= 0xD800 && v < 0xDC00 && e - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                        p += 2; uint32_t lo; if (!hex4(lo)) return fail("bad \\u"); v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00); }
                    utf8(o, v); break; }
                default: o += c;
                }
            } else o += *p++;
        }
        if (p >= e) return fail("unterminated string");
        ++p; return true;
    }
    bool value(Json& j, int depth) {
        if (depth > 64) return fail("nesting too deep");
        ws(); if (p >= e) return fail("unexpected end");
        const char c = *p;
        if (c == '{') {
            ++p; j.type = Json::Obj; ws();
            if (p < e && *p == '}') { ++p; return true; }
            for (;;) {
                ws(); std::string k; if (!string(k)) return false;
                ws(); if (p >= e || *p != ':') return fail("expected ':'"); ++p;
                j.obj.emplace_back(std::move(k), Json{});
                if (!value(j.obj.back().second, depth + 1)) return false;
                ws(); if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == '}') { ++p; return true; }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            ++p; j.type = Json::Arr; ws();
            if (p < e && *p == ']') { ++p; return true; }
            for (;;) {
                j.arr.emplace_back();
                if (!value(j.arr.back(), depth + 1)) return false;
                ws(); if (p < e && *p == ',') { ++p; continue; }
                if (p < e && *p == ']') { ++p; return true; }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') { j.type = Json::Str; return string(j.str); }
        if (lit("true")) { j.type = Json::Bool; j.b = true; return true; }
        if (lit("false")) { j.type = Json::Bool; j.b = false; return true; }
        if (lit("null")) { j.type = Json::Null; return true; }
        if (lit("NaN") || lit("Infinity") || lit("-Infinity")) return fail("non-finite number");
        // locale-independent number parse
        const char* s = p; if (p < e && (*p == '-' || *p == '+')) ++p;
        while (p < e && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '-' || *p == '+')) ++p;
        const char* numStart = (*s == '+') ? s + 1 : s;
        auto r = std::from_chars(numStart, p, j.num);
        if (r.ec != std::errc() || r.ptr != p) return fail("bad number");
        j.type = Json::Num; return true;
    }
public:
    bool parse(const char* begin, size_t n, Json& out, std::string& error) {
        p = begin; e = begin + n; err.clear();
        if (n >= 3 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
        const bool ok = value(out, 0);
        error = err; return ok;
    }
};

inline bool readFile(const std::string& utf8Path, std::string& data) {
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8Path.c_str(), -1, nullptr, 0);
    if (n <= 0) return false;
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8Path.c_str(), -1, &w[0], n);
    FILE* f = _wfopen(w.c_str(), L"rb");
#else
    FILE* f = std::fopen(utf8Path.c_str(), "rb");
#endif
    if (!f) return false;
    data.clear(); char buf[65536]; size_t got;
    while ((got = std::fread(buf, 1, sizeof buf, f)) > 0) {
        data.append(buf, got);
        if (data.size() > (64u << 20)) { std::fclose(f); return false; }  // 64 MB sanity cap
    }
    std::fclose(f); return true;
}

// ------------------------------------------------------------------ activations
enum class Act { Identity, Tanh, Hardtanh, ReLU, LeakyReLU, Sigmoid, SiLU, Softsign };
struct Activation {
    Act type = Act::Identity; float slope = 0.01f;
    inline float operator()(float x) const {
        switch (type) {
        case Act::Tanh: return std::tanh(x);
        case Act::Hardtanh: return std::min(1.0f, std::max(-1.0f, x));
        case Act::ReLU: return x > 0.0f ? x : 0.0f;
        case Act::LeakyReLU: return x >= 0.0f ? x : x * slope;
        case Act::Sigmoid: return 1.0f / (1.0f + std::exp(-x));
        case Act::SiLU: return x / (1.0f + std::exp(-x));
        case Act::Softsign: return x / (1.0f + std::fabs(x));
        default: return x;
        }
    }
};
inline bool parseActivation(const Json* j, Activation& a, std::string& err) {
    std::string name;
    if (!j || j->isNull()) { a.type = Act::Identity; return true; }
    if (j->type == Json::Str) name = j->str;
    else if (j->type == Json::Obj) {
        name = j->strOr("type", "");
        a.slope = float(j->numOr("negative_slope", 0.01));
        if (j->get("min_val") || j->get("max_val")) { err = "parameterised activation '" + name + "' is not supported"; return false; }
    } else { err = "bad activation entry"; return false; }
    if (name == "Tanh" || name == "Fasttanh") a.type = Act::Tanh;
    else if (name == "Hardtanh") a.type = Act::Hardtanh;
    else if (name == "ReLU") a.type = Act::ReLU;
    else if (name == "LeakyReLU") a.type = Act::LeakyReLU;
    else if (name == "Sigmoid") a.type = Act::Sigmoid;
    else if (name == "SiLU") a.type = Act::SiLU;
    else if (name == "Softsign") a.type = Act::Softsign;
    else { err = "activation '" + name + "' is not supported"; return false; }
    return true;
}

// ------------------------------------------------------------------ history ring
// Columns of `rows` floats. Power-of-two ring plus a mirrored tail so every
// tap read for a block is one contiguous run of columns.
struct History {
    int rows = 0, size = 0, mask = 0, mbs = 0, wp = 0;
    std::vector<float> buf;
    void init(int r, int lookback, int maxBlock) {
        rows = r; mbs = maxBlock; size = 1;
        while (size < lookback + maxBlock + 1) size <<= 1;
        mask = size - 1; buf.assign(size_t(rows) * size_t(size + mbs), 0.0f); wp = 0;
    }
    void write(const float* src, int n) {  // n columns, n <= mbs
        const int first = std::min(n, size - wp);
        std::memcpy(&buf[size_t(wp) * rows], src, sizeof(float) * size_t(first) * rows);
        if (first < n) std::memcpy(&buf[0], src + size_t(first) * rows, sizeof(float) * size_t(n - first) * rows);
        std::memcpy(&buf[size_t(size) * rows], &buf[0], sizeof(float) * size_t(mbs) * rows);
        wp = (wp + n) & mask;
    }
    // first column of a block of n just written, shifted `back` columns into the past
    const float* block(int n, int back) const { return &buf[size_t((wp - n - back) & mask) * rows]; }
    void fill(const float* column) {   // steady state: every column equal
        for (int c = 0; c < size + mbs; ++c) std::memcpy(&buf[size_t(c) * rows], column, sizeof(float) * rows);
    }
    const float* last() const { return &buf[size_t((wp - 1) & mask) * rows]; }
};

// ------------------------------------------------------------------ WaveNet
class WaveNet {
public:
    static constexpr int kMaxBlock = 128;
    std::string error;
    int receptiveField = 1;

    bool build(const Json& config, const Json& weightsJson) {
        const Json* layers = config.get("layers");
        if (!layers || layers->type != Json::Arr || layers->arr.empty()) return bad("WaveNet: no layer arrays");
        if (const Json* h = config.get("head"); h && !h->isNull()) return bad("WaveNet post-stack head is not supported");
        if (const Json* c = config.get("condition_dsp"); c && !c->isNull()) return bad("WaveNet condition DSP is not supported");
        if (config.numOr("in_channels", 1) != 1) return bad("only mono-input models are supported");
        if (weightsJson.type != Json::Arr) return bad("weights missing");
        std::vector<float> w; w.reserve(weightsJson.arr.size());
        for (auto& v : weightsJson.arr) { if (v.type != Json::Num || !std::isfinite(v.num)) return bad("non-numeric weight"); w.push_back(float(v.num)); }
        size_t pos = 0;
        auto take = [&](float& dst) { if (pos >= w.size()) return false; dst = w[pos++]; return true; };

        for (size_t ai = 0; ai < layers->arr.size(); ++ai) {
            const Json& la = layers->arr[ai];
            Array A;
            if (!parseArray(la, A)) return false;
            if (ai == 0 && A.inSize != 1) return bad("first layer array must take 1 input");
            if (ai > 0) {
                if (A.inSize != arrays.back().C) return bad("layer array input_size mismatch");
                if (A.headIn != arrays.back().headOut) return bad("layer array head size mismatch");
            }
            // weights: rechannel (C x in, no bias)
            A.rech.assign(size_t(A.C) * A.inSize, 0.0f);
            for (int i = 0; i < A.C; ++i) for (int j = 0; j < A.inSize; ++j) if (!take(A.rech[size_t(j) * A.C + i])) return bad("too few weights");
            for (auto& L : A.layers) {
                const int Z = L.Z, C = A.C, B = L.B, K = L.K;
                L.conv.assign(size_t(K) * Z * C, 0.0f);       // [k][j][r]  (column-major per tap)
                for (int r = 0; r < Z; ++r) for (int j = 0; j < C; ++j) for (int k = 0; k < K; ++k)
                    if (!take(L.conv[size_t(k) * Z * C + size_t(j) * Z + r])) return bad("too few weights");
                L.convB.resize(Z); for (int r = 0; r < Z; ++r) if (!take(L.convB[r])) return bad("too few weights");
                L.mix.resize(Z); for (int r = 0; r < Z; ++r) if (!take(L.mix[r])) return bad("too few weights");  // condition_size == 1
                if (L.l1x1) {
                    L.l1.assign(size_t(C) * B, 0.0f);          // [b][c]
                    for (int c = 0; c < C; ++c) for (int b = 0; b < B; ++b) if (!take(L.l1[size_t(b) * C + c])) return bad("too few weights");
                    L.l1B.resize(C); for (int c = 0; c < C; ++c) if (!take(L.l1B[c])) return bad("too few weights");
                }
                if (L.h1x1) {
                    L.h1.assign(size_t(L.H1) * B, 0.0f);       // [b][h]
                    for (int h = 0; h < L.H1; ++h) for (int b = 0; b < B; ++b) if (!take(L.h1[size_t(b) * L.H1 + h])) return bad("too few weights");
                    L.h1B.resize(L.H1); for (int h = 0; h < L.H1; ++h) if (!take(L.h1B[h])) return bad("too few weights");
                }
            }
            // head rechannel conv (headOut x headIn x hk), optional bias
            A.head.assign(size_t(A.hk) * A.headOut * A.headIn, 0.0f);  // [k][j][o]
            for (int o = 0; o < A.headOut; ++o) for (int j = 0; j < A.headIn; ++j) for (int k = 0; k < A.hk; ++k)
                if (!take(A.head[size_t(k) * A.headOut * A.headIn + size_t(j) * A.headOut + o])) return bad("too few weights");
            A.headB.assign(A.headOut, 0.0f);
            if (A.headBias) for (int o = 0; o < A.headOut; ++o) if (!take(A.headB[o])) return bad("too few weights");
            arrays.push_back(std::move(A));
        }
        if (arrays.back().headOut != 1) return bad("only mono-output models are supported");
        if (!take(headScale)) return bad("too few weights");
        if (pos != w.size()) return bad("too many weights (" + std::to_string(w.size() - pos) + " extra)");

        // buffers
        receptiveField = 1;
        for (auto& A : arrays) {
            int maxZ = 0;
            for (auto& L : A.layers) { L.hist.init(A.C, (L.K - 1) * L.D, kMaxBlock); receptiveField += (L.K - 1) * L.D; maxZ = std::max(maxZ, L.Z); }
            A.headHist.init(A.headIn, (A.hk - 1) * A.hd, kMaxBlock); receptiveField += (A.hk - 1) * A.hd;
            A.x.assign(size_t(A.C) * kMaxBlock, 0.0f);
            A.z.assign(size_t(maxZ) * kMaxBlock, 0.0f);
            A.headIn_.assign(size_t(A.headIn) * kMaxBlock, 0.0f);
            A.headOut_.assign(size_t(A.headOut) * kMaxBlock, 0.0f);
        }
        cond.assign(kMaxBlock, 0.0f);
        return true;
    }

    // n <= kMaxBlock
    void process(const float* in, float* out, int n) {
        for (int f = 0; f < n; ++f) cond[f] = in[f];
        const float* prevX = cond.data(); int prevRows = 1;
        const float* prevHead = nullptr;
        for (auto& A : arrays) {
            // rechannel
            for (int f = 0; f < n; ++f) {
                float* xf = &A.x[size_t(f) * A.C];
                const float* pf = prevX + size_t(f) * prevRows;
                for (int c = 0; c < A.C; ++c) xf[c] = 0.0f;
                for (int j = 0; j < prevRows; ++j) { const float s = pf[j]; const float* wj = &A.rech[size_t(j) * A.C]; for (int c = 0; c < A.C; ++c) xf[c] += wj[c] * s; }
            }
            if (prevHead) std::memcpy(A.headIn_.data(), prevHead, sizeof(float) * size_t(n) * A.headIn);
            else std::fill(A.headIn_.begin(), A.headIn_.begin() + size_t(n) * A.headIn, 0.0f);
            for (auto& L : A.layers) layer(A, L, n);
            // head conv
            A.headHist.write(A.headIn_.data(), n);
            for (int f = 0; f < n; ++f) {
                float* o = &A.headOut_[size_t(f) * A.headOut];
                for (int q = 0; q < A.headOut; ++q) o[q] = A.headB[q];
                for (int k = 0; k < A.hk; ++k) {
                    const float* src = A.headHist.block(n, (A.hk - 1 - k) * A.hd) + size_t(f) * A.headIn;
                    const float* wk = &A.head[size_t(k) * A.headOut * A.headIn];
                    for (int j = 0; j < A.headIn; ++j) { const float s = src[j]; const float* wj = wk + size_t(j) * A.headOut; for (int q = 0; q < A.headOut; ++q) o[q] += wj[q] * s; }
                }
            }
            prevX = A.x.data(); prevRows = A.C; prevHead = A.headOut_.data();
        }
        for (int f = 0; f < n; ++f) out[f] = prevHead[f] * headScale;
    }

    // Run constant input until every history is in steady state, then remember
    // one column per history so reset() can restore it without re-running.
    void prewarm(float x = 0.0f) {
        float in[kMaxBlock], out[kMaxBlock];
        std::fill(in, in + kMaxBlock, x);
        for (int done = 0; done < receptiveField + kMaxBlock; done += kMaxBlock) process(in, out, kMaxBlock);
        warm.clear();
        for (auto& A : arrays) {
            for (auto& L : A.layers) warm.emplace_back(L.hist.last(), L.hist.last() + A.C);
            warm.emplace_back(A.headHist.last(), A.headHist.last() + A.headIn);
        }
    }
    void reset() {   // back to the prewarmed (silent-input) state
        if (warm.empty()) { prewarm(); return; }
        size_t i = 0;
        for (auto& A : arrays) { for (auto& L : A.layers) L.hist.fill(warm[i++].data()); A.headHist.fill(warm[i++].data()); }
    }
    long macsPerSample() const {
        long m = 0;
        for (auto& A : arrays) {
            for (auto& L : A.layers) m += long(L.K) * L.Z * A.C + L.Z + (L.l1x1 ? long(L.B) * A.C : 0) + (L.h1x1 ? long(L.B) * L.H1 : 0);
            m += long(A.hk) * A.headOut * A.headIn + long(A.C) * (&A == &arrays.front() ? 1 : arrays.front().C);
        }
        return m;
    }

private:
    struct Layer {
        int K = 1, D = 1, B = 0, Z = 0, H1 = 0; bool gated = false, l1x1 = true, h1x1 = false;
        Activation act, gateAct;
        std::vector<float> conv, convB, mix, l1, l1B, h1, h1B;
        History hist;
    };
    struct Array {
        int inSize = 1, C = 0, headIn = 0, headOut = 1, hk = 1, hd = 1; bool headBias = false;
        std::vector<Layer> layers;
        std::vector<float> rech, head, headB;
        History headHist;
        std::vector<float> x, z, headIn_, headOut_;
    };
    std::vector<Array> arrays;
    std::vector<float> cond;
    std::vector<std::vector<float>> warm;
    float headScale = 1.0f;

    bool bad(const std::string& m) { error = m; return false; }

    static bool inactiveFilm(const Json& la, const char* key) {
        const Json* j = la.get(key);
        if (!j || j->isNull()) return true;
        if (j->type == Json::Bool) return !j->b;
        if (j->type == Json::Obj) return !j->boolOr("active", true);
        return false;
    }

    bool parseArray(const Json& la, Array& A) {
        A.inSize = int(la.numOr("input_size", 0)); A.C = int(la.numOr("channels", 0));
        if (la.numOr("condition_size", 0) != 1) return bad("condition_size != 1 is not supported");
        if (A.inSize < 1 || A.C < 1 || A.C > 256) return bad("bad channel counts");
        const int B = int(la.numOr("bottleneck", A.C));
        if (la.numOr("groups_input", 1) != 1 || la.numOr("groups_input_mixin", 1) != 1) return bad("grouped convolutions are not supported");
        for (const char* f : {"conv_pre_film", "conv_post_film", "input_mixin_pre_film", "input_mixin_post_film", "activation_pre_film",
                              "activation_post_film", "layer1x1_post_film", "head1x1_post_film"})
            if (!inactiveFilm(la, f)) return bad("FiLM conditioning is not supported");
        if (const Json* s = la.get("slimmable"); s && !s->isNull()) return bad("in-layer slimming is not supported");
        bool l1x1 = true;
        if (const Json* l = la.get("layer1x1")) { l1x1 = l->boolOr("active", true); if (l->numOr("groups", 1) != 1) return bad("grouped layer1x1 is not supported"); }
        if (!l1x1 && B != A.C) return bad("bottleneck must equal channels without layer1x1");
        bool h1x1 = false; int H1 = A.C;
        if (const Json* h = la.get("head1x1")) { h1x1 = h->boolOr("active", false); H1 = int(h->numOr("out_channels", A.C)); if (h1x1 && h->numOr("groups", 1) != 1) return bad("grouped head1x1 is not supported"); }
        A.headIn = h1x1 ? H1 : B;
        if (const Json* h = la.get("head"); h && !h->isNull()) {
            A.headOut = int(h->numOr("out_channels", 1)); A.hk = int(h->numOr("kernel_size", 1));
            A.hd = int(h->numOr("head_dilation", 1)); A.headBias = h->boolOr("bias", false);
        } else if (la.get("head_size")) {
            A.headOut = int(la.numOr("head_size", 1)); A.hk = 1; A.hd = 1; A.headBias = la.boolOr("head_bias", false);
        } else return bad("layer array has no head");
        if (A.hk < 1 || A.hd < 1 || A.headOut < 1) return bad("bad head");
        const Json* dil = la.get("dilations");
        if (!dil || dil->type != Json::Arr || dil->arr.empty()) return bad("no dilations");
        const size_t n = dil->arr.size();
        const Json* ks = la.get("kernel_sizes"); const Json* k1 = la.get("kernel_size");
        const Json* acts = la.get("activation");
        const Json* gm = la.get("gating_mode"); const Json* sec = la.get("secondary_activation");
        for (size_t i = 0; i < n; ++i) {
            Layer L; L.B = B; L.l1x1 = l1x1; L.h1x1 = h1x1; L.H1 = H1;
            L.D = int(dil->arr[i].num);
            if (ks && ks->type == Json::Arr) { if (ks->arr.size() != n) return bad("kernel_sizes length"); L.K = int(ks->arr[i].num); }
            else if (k1 && k1->type == Json::Num) L.K = int(k1->num);
            else return bad("no kernel size");
            if (L.K < 1 || L.D < 1 || L.K * L.D > 1 << 20) return bad("bad kernel/dilation");
            const Json* a = acts && acts->type == Json::Arr ? (i < acts->arr.size() ? &acts->arr[i] : nullptr) : acts;
            if (!a) return bad("missing activation");
            std::string e; if (!parseActivation(a, L.act, e)) return bad(e);
            std::string mode = "none";
            if (gm && gm->type == Json::Arr) { if (i >= gm->arr.size() || gm->arr[i].type != Json::Str) return bad("bad gating_mode"); mode = gm->arr[i].str; }
            else if (gm && gm->type == Json::Str) mode = gm->str;
            else if (la.boolOr("gated", false)) mode = "gated";
            if (mode == "gated") {
                L.gated = true; L.gateAct.type = Act::Sigmoid;
                const Json* s = sec && sec->type == Json::Arr ? (i < sec->arr.size() ? &sec->arr[i] : nullptr) : nullptr;
                if (s && !s->isNull()) { if (!parseActivation(s, L.gateAct, e)) return bad(e); }
            } else if (mode != "none") return bad("gating mode '" + mode + "' is not supported");
            L.Z = L.gated ? 2 * B : B;
            A.layers.push_back(std::move(L));
        }
        return true;
    }

    // Dilated conv with the output width (and input width) known at compile
    // time: the accumulator stays in registers across all taps of a frame.
    template <int Z, int C> void convZC(const Layer& L, float* z, int n) const {
        // 4 frames at a time: 4*Z/4 independent vector accumulators hide the
        // add latency, and each weight load is reused four times.
        const int K = L.K;
        const float* srcs[32];
        for (int k = 0; k < K; ++k) srcs[k] = L.hist.block(n, (K - 1 - k) * L.D);
        int f = 0;
        for (; f + 4 <= n; f += 4) {
            float a0[Z], a1[Z], a2[Z], a3[Z];
            for (int r = 0; r < Z; ++r) {
                const float b = L.convB[r], m = L.mix[r];
                a0[r] = b + m * cond[f]; a1[r] = b + m * cond[f + 1]; a2[r] = b + m * cond[f + 2]; a3[r] = b + m * cond[f + 3];
            }
            const float* w = L.conv.data();
            for (int k = 0; k < K; ++k, w += Z * C) {
                const float* s0 = srcs[k] + size_t(f) * C;
                for (int j = 0; j < C; ++j) {
                    const float x0 = s0[j], x1 = s0[C + j], x2 = s0[2 * C + j], x3 = s0[3 * C + j];
                    const float* wj = w + j * Z;
                    for (int r = 0; r < Z; ++r) { const float wr = wj[r]; a0[r] += wr * x0; a1[r] += wr * x1; a2[r] += wr * x2; a3[r] += wr * x3; }
                }
            }
            float* zf = z + size_t(f) * Z;
            std::memcpy(zf, a0, sizeof a0); std::memcpy(zf + Z, a1, sizeof a1); std::memcpy(zf + 2 * Z, a2, sizeof a2); std::memcpy(zf + 3 * Z, a3, sizeof a3);
        }
        for (; f < n; ++f) {
            float acc[Z];
            const float cf = cond[f];
            for (int r = 0; r < Z; ++r) acc[r] = L.convB[r] + L.mix[r] * cf;
            const float* w = L.conv.data();
            for (int k = 0; k < K; ++k, w += Z * C) {
                const float* sf = srcs[k] + size_t(f) * C;
                for (int j = 0; j < C; ++j) { const float s = sf[j]; const float* wj = w + j * Z; for (int r = 0; r < Z; ++r) acc[r] += wj[r] * s; }
            }
            std::memcpy(z + size_t(f) * Z, acc, sizeof acc);
        }
    }
#ifdef ZNAM_SSE
    // SSE kernel for Z % 4 == 0: FB frames at a time, Z/4 vectors per frame.
    template <int Z, int C, int FB> void convSse(const Layer& L, float* z, int n) const {
        constexpr int V = Z / 4;
        const int K = L.K;
        const float* srcs[32];
        for (int k = 0; k < K; ++k) srcs[k] = L.hist.block(n, (K - 1 - k) * L.D);
        int f = 0;
        for (; f + FB <= n; f += FB) {
            __m128 acc[FB][V];
            for (int v = 0; v < V; ++v) {
                const __m128 b = _mm_loadu_ps(&L.convB[4 * v]), m = _mm_loadu_ps(&L.mix[4 * v]);
                for (int q = 0; q < FB; ++q) acc[q][v] = _mm_add_ps(b, _mm_mul_ps(m, _mm_set1_ps(cond[f + q])));
            }
            const float* w = L.conv.data();
            for (int k = 0; k < K; ++k, w += Z * C) {
                const float* s0 = srcs[k] + size_t(f) * C;
                for (int j = 0; j < C; ++j) {
                    __m128 x[FB];
                    for (int q = 0; q < FB; ++q) x[q] = _mm_set1_ps(s0[q * C + j]);
                    for (int v = 0; v < V; ++v) {
                        const __m128 wv = _mm_loadu_ps(w + j * Z + 4 * v);
                        for (int q = 0; q < FB; ++q) acc[q][v] = _mm_add_ps(acc[q][v], _mm_mul_ps(wv, x[q]));
                    }
                }
            }
            for (int q = 0; q < FB; ++q) for (int v = 0; v < V; ++v) _mm_storeu_ps(z + size_t(f + q) * Z + 4 * v, acc[q][v]);
        }
        for (; f < n; ++f) {
            __m128 acc[V];
            for (int v = 0; v < V; ++v) acc[v] = _mm_add_ps(_mm_loadu_ps(&L.convB[4 * v]), _mm_mul_ps(_mm_loadu_ps(&L.mix[4 * v]), _mm_set1_ps(cond[f])));
            const float* w = L.conv.data();
            for (int k = 0; k < K; ++k, w += Z * C) {
                const float* sf = srcs[k] + size_t(f) * C;
                for (int j = 0; j < C; ++j) {
                    const __m128 x = _mm_set1_ps(sf[j]);
                    for (int v = 0; v < V; ++v) acc[v] = _mm_add_ps(acc[v], _mm_mul_ps(_mm_loadu_ps(w + j * Z + 4 * v), x));
                }
            }
            for (int v = 0; v < V; ++v) _mm_storeu_ps(z + size_t(f) * Z + 4 * v, acc[v]);
        }
    }
#endif
    bool convFixed(const Layer& L, int C, float* z, int n) const {
        if (L.K > 32) return false;
#ifdef ZNAM_SSE
        if (L.Z == 4 && C == 4) { convSse<4, 4, 4>(L, z, n); return true; }
        if (L.Z == 8 && C == 8) { convSse<8, 8, 4>(L, z, n); return true; }
        if (L.Z == 8 && C == 4) { convSse<8, 4, 4>(L, z, n); return true; }
        if (L.Z == 12 && C == 12) { convSse<12, 12, 3>(L, z, n); return true; }
        if (L.Z == 16 && C == 16) { convSse<16, 16, 2>(L, z, n); return true; }
        if (L.Z == 16 && C == 8) { convSse<16, 8, 2>(L, z, n); return true; }
        if (L.Z == 24 && C == 12) { convSse<24, 12, 2>(L, z, n); return true; }
        if (L.Z == 32 && C == 16) { convSse<32, 16, 1>(L, z, n); return true; }
#endif
#define ZNAM_CASE(Zv, Cv) if (L.Z == Zv && C == Cv) { convZC<Zv, Cv>(L, z, n); return true; }
        ZNAM_CASE(2, 2) ZNAM_CASE(3, 3) ZNAM_CASE(4, 4) ZNAM_CASE(6, 6) ZNAM_CASE(8, 8) ZNAM_CASE(12, 12) ZNAM_CASE(16, 16)
        ZNAM_CASE(4, 2) ZNAM_CASE(6, 3) ZNAM_CASE(8, 4) ZNAM_CASE(12, 6) ZNAM_CASE(16, 8) ZNAM_CASE(24, 12) ZNAM_CASE(32, 16)
#undef ZNAM_CASE
        return false;
    }
    template <class F> static void actLoop(float* z, int n, int Z, int B, F act) {
        for (int f = 0; f < n; ++f) { float* zf = z + size_t(f) * Z; for (int b = 0; b < B; ++b) zf[b] = act(zf[b]); }
    }
    static void applyAct(const Layer& L, float* z, int n) {
        const int Z = L.Z, B = L.B;
        if (L.gated) {
            for (int f = 0; f < n; ++f) { float* zf = z + size_t(f) * Z; for (int b = 0; b < B; ++b) zf[b] = L.act(zf[b]) * L.gateAct(zf[b + B]); }
            return;
        }
        switch (L.act.type) {
        case Act::LeakyReLU: { const float sl = L.act.slope; actLoop(z, n, Z, B, [sl](float x) { return x >= 0.0f ? x : x * sl; }); break; }
        case Act::Tanh: actLoop(z, n, Z, B, [](float x) { return std::tanh(x); }); break;
        case Act::ReLU: actLoop(z, n, Z, B, [](float x) { return x > 0.0f ? x : 0.0f; }); break;
        default: { const Activation a = L.act; actLoop(z, n, Z, B, [a](float x) { return a(x); }); }
        }
    }

#ifdef ZNAM_SSE
    // head sum + layer1x1 residual for B, C multiples of 4 (no head1x1)
    template <int B, int C> void tailSse(Array& A, const Layer& L, const float* z, int n) const {
        constexpr int VB = B / 4, VC = C / 4;
        __m128 wl[B][VC], bl[VC];
        for (int b = 0; b < B; ++b) for (int v = 0; v < VC; ++v) wl[b][v] = _mm_loadu_ps(&L.l1[size_t(b) * C + 4 * v]);
        for (int v = 0; v < VC; ++v) bl[v] = _mm_loadu_ps(&L.l1B[4 * v]);
        const int Z = L.Z;
        for (int f = 0; f < n; ++f) {
            const float* zf = z + size_t(f) * Z;
            float* hf = &A.headIn_[size_t(f) * B];
            for (int v = 0; v < VB; ++v) _mm_storeu_ps(hf + 4 * v, _mm_add_ps(_mm_loadu_ps(hf + 4 * v), _mm_loadu_ps(zf + 4 * v)));
            float* xf = &A.x[size_t(f) * C];
            __m128 acc[VC];
            for (int v = 0; v < VC; ++v) acc[v] = _mm_add_ps(_mm_loadu_ps(xf + 4 * v), bl[v]);
            for (int b = 0; b < B; ++b) { const __m128 a = _mm_set1_ps(zf[b]); for (int v = 0; v < VC; ++v) acc[v] = _mm_add_ps(acc[v], _mm_mul_ps(wl[b][v], a)); }
            for (int v = 0; v < VC; ++v) _mm_storeu_ps(xf + 4 * v, acc[v]);
        }
    }
#endif

    void layer(Array& A, Layer& L, int n) {
        const int C = A.C, Z = L.Z, B = L.B, K = L.K;
        L.hist.write(A.x.data(), n);
        float* z = A.z.data();
        if (!convFixed(L, C, z, n)) {
            for (int f = 0; f < n; ++f) {
                float* zf = z + size_t(f) * Z;
                const float cf = cond[f];
                for (int r = 0; r < Z; ++r) zf[r] = L.convB[r] + L.mix[r] * cf;
            }
            for (int k = 0; k < K; ++k) {
                const float* src = L.hist.block(n, (K - 1 - k) * L.D);
                const float* wk = &L.conv[size_t(k) * Z * C];
                for (int f = 0; f < n; ++f) {
                    float* zf = z + size_t(f) * Z; const float* sf = src + size_t(f) * C;
                    for (int j = 0; j < C; ++j) { const float s = sf[j]; const float* wj = wk + size_t(j) * Z; for (int r = 0; r < Z; ++r) zf[r] += wj[r] * s; }
                }
            }
        }
        applyAct(L, z, n);
#ifdef ZNAM_SSE
        if (!L.h1x1 && L.l1x1 && B == 8 && C == 8) { tailSse<8, 8>(A, L, z, n); return; }
        if (!L.h1x1 && L.l1x1 && B == 16 && C == 16) { tailSse<16, 16>(A, L, z, n); return; }
        if (!L.h1x1 && L.l1x1 && B == 4 && C == 4) { tailSse<4, 4>(A, L, z, n); return; }
#endif
        for (int f = 0; f < n; ++f) {
            float* zf = z + size_t(f) * Z;
            // head contribution
            float* hf = &A.headIn_[size_t(f) * A.headIn];
            if (L.h1x1) {
                for (int h = 0; h < L.H1; ++h) hf[h] += L.h1B[h];
                for (int b = 0; b < B; ++b) { const float a = zf[b]; const float* wb = &L.h1[size_t(b) * L.H1]; for (int h = 0; h < L.H1; ++h) hf[h] += wb[h] * a; }
            } else for (int b = 0; b < B; ++b) hf[b] += zf[b];
            // residual
            if (L.l1x1) {
                float* xf = &A.x[size_t(f) * C];
                for (int c = 0; c < C; ++c) xf[c] += L.l1B[c];
                for (int b = 0; b < B; ++b) { const float a = zf[b]; const float* wb = &L.l1[size_t(b) * C]; for (int c = 0; c < C; ++c) xf[c] += wb[c] * a; }
            }
        }
    }
};

// ------------------------------------------------------------------ model file
struct ModelInfo {
    std::string name, gear, modeledBy, toneType, arch;
    double loudness = 0; bool hasLoudness = false;
    double inputDbu = 0; bool hasInputDbu = false;
    int sampleRate = 48000;
};

// A loaded .nam file: one WaveNet, or the submodels of a SlimmableContainer
// (ascending max_value; size s in [0,1] picks the first with s < max_value).
class NamModel {
public:
    static constexpr int kMaxBlock = WaveNet::kMaxBlock;
    ModelInfo info;
    std::string error;
    struct Sub { double maxValue = 1.0; std::unique_ptr<WaveNet> net; };
    std::vector<Sub> subs;

    bool loadFile(const std::string& path) {
        std::string data;
        if (!readFile(path, data)) { error = "cannot read file"; return false; }
        return loadText(data);
    }
    bool loadText(const std::string& text) {
        Json root; JsonParser jp; std::string e;
        if (!jp.parse(text.data(), text.size(), root, e)) { error = "not a valid .nam file (" + e + ")"; return false; }
        if (root.type != Json::Obj) { error = "not a valid .nam file"; return false; }
        const std::string arch = root.strOr("architecture", "");
        info.arch = arch;
        info.sampleRate = int(root.numOr("sample_rate", 48000));
        if (const Json* md = root.get("metadata"); md && md->type == Json::Obj) {
            info.name = md->strOr("name", "");
            std::string make = md->strOr("gear_make", ""), model = md->strOr("gear_model", "");
            info.gear = model.empty() ? make : (make.empty() || model.find(make) != std::string::npos ? model : make + " " + model);
            info.modeledBy = md->strOr("modeled_by", "");
            info.toneType = md->strOr("tone_type", "");
            if (const Json* l = md->get("loudness"); l && l->type == Json::Num) { info.loudness = l->num; info.hasLoudness = true; }
            if (const Json* l = md->get("input_level_dbu"); l && l->type == Json::Num) { info.inputDbu = l->num; info.hasInputDbu = true; }
        }
        if (info.sampleRate < 8000 || info.sampleRate > 384000) { error = "bad sample_rate"; return false; }
        if (arch == "WaveNet") {
            Sub s; s.net = std::make_unique<WaveNet>();
            const Json* cfg = root.get("config"); const Json* w = root.get("weights");
            if (!cfg || !w) { error = "missing config/weights"; return false; }
            if (!s.net->build(*cfg, *w)) { error = s.net->error; return false; }
            subs.push_back(std::move(s));
        } else if (arch == "SlimmableContainer") {
            const Json* cfg = root.get("config"); const Json* sm = cfg ? cfg->get("submodels") : nullptr;
            if (!sm || sm->type != Json::Arr || sm->arr.empty()) { error = "container has no submodels"; return false; }
            for (auto& entry : sm->arr) {
                const Json* m = entry.get("model");
                if (!m || m->strOr("architecture", "") != "WaveNet") { error = "container submodel is not a WaveNet"; return false; }
                if (int(m->numOr("sample_rate", info.sampleRate)) != info.sampleRate) { error = "submodel sample rate mismatch"; return false; }
                Sub s; s.maxValue = entry.numOr("max_value", 1.0); s.net = std::make_unique<WaveNet>();
                const Json* c = m->get("config"); const Json* w = m->get("weights");
                if (!c || !w) { error = "submodel missing config/weights"; return false; }
                if (!s.net->build(*c, *w)) { error = s.net->error; return false; }
                if (!subs.empty() && s.maxValue <= subs.back().maxValue) { error = "submodels not sorted"; return false; }
                subs.push_back(std::move(s));
            }
            if (subs.back().maxValue < 1.0) { error = "container does not cover size 1.0"; return false; }
        } else {
            error = arch.empty() ? std::string("not a .nam model") : "architecture '" + arch + "' is not supported (WaveNet only)";
            return false;
        }
        if (info.name.empty()) info.name = "NAM model";
        for (auto& s : subs) s.net->prewarm();
        return true;
    }
    int indexForSize(double s) const {
        for (int i = 0; i < int(subs.size()); ++i) if (s < subs[i].maxValue) return i;
        return int(subs.size()) - 1;
    }
};

// ------------------------------------------------------------------ resampler
// Streaming windowed-sinc resampler (Kaiser, table-driven), any rate pair.
// Output sample k sits at input time k*fin/fout - delay; delay is chosen by the
// caller (>= halfWidth()) so up+down can sum to a whole number of host samples.
class Resampler {
public:
    void init(int fin_, int fout_, double delayIn, double cutoffHz) {
        fin = fin_; fout = fout_; delay = delayIn;
        fc = cutoffHz / fin;                                   // cycles per input sample
        hw = kZeros / (2.0 * fc) * 0.5;                        // half width in input samples
        hw = std::max(hw, 4.0);
        taps = int(std::ceil(hw)) * 2 + 2;
        const int tableLen = int(std::ceil(hw * kOver)) + 2;
        table.assign(size_t(tableLen), 0.0f);
        const double beta = 7.5, i0b = besselI0(beta);   // ~75 dB stopband
        for (int i = 0; i < tableLen; ++i) {
            const double x = double(i) / kOver;
            if (x >= hw) { table[i] = 0.0f; continue; }
            const double t = x / hw, win = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - t * t))) / i0b;
            const double a = 2.0 * fc * x * kPi_d;
            table[i] = float(2.0 * fc * (x == 0.0 ? 1.0 : std::sin(a) / a) * win);
        }
        ringSize = 1; while (ringSize < taps + 4 + 1024) ringSize <<= 1;
        ring.assign(size_t(ringSize), 0.0f);
        reset();
    }
    double halfWidth() const { return hw; }
    void reset() { std::fill(ring.begin(), ring.end(), 0.0f); nIn = 0; kOut = 0; }
    // push one input sample; emits 0..n outputs into out (returns count)
    int push(float x, float* out, int cap) {
        ring[size_t(nIn & (ringSize - 1))] = x; ++nIn;
        int produced = 0;
        // output k is ready once its window's right edge is in: k*fin/fout - delay + hw <= nIn-1
        while (produced < cap) {
            const double t = double(kOut * int64_t(fin)) / fout - delay;   // input time of output kOut
            if (t + hw > double(nIn - 1)) break;
            out[produced++] = sample(t);
            ++kOut;   // int64 counters: exact for centuries of audio
        }
        return produced;
    }
private:
    static constexpr double kZeros = 48.0;   // zero crossings across the window
    static constexpr int kOver = 512;
    static constexpr double kPi_d = 3.14159265358979323846;
    int fin = 48000, fout = 48000, taps = 0, ringSize = 0;
    double delay = 0, fc = 0.5, hw = 8;
    int64_t nIn = 0, kOut = 0;
    std::vector<float> table, ring;
    static double besselI0(double x) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; }
    float sample(double t) const {
        const int64_t lo = int64_t(std::ceil(t - hw)), hi = int64_t(std::floor(t + hw));
        float acc = 0.0f;
        for (int64_t i = std::max<int64_t>(lo, nIn - ringSize + 1); i <= hi; ++i) {
            if (i < 0) continue;
            const double x = std::fabs(t - double(i)) * kOver;
            const int xi = int(x); const float fr = float(x - xi);
            const float h = table[size_t(xi)] + fr * (table[size_t(xi) + 1] - table[size_t(xi)]);
            acc += h * ring[size_t(i & (ringSize - 1))];
        }
        return acc;
    }
};

// ------------------------------------------------------------------ host-rate block
// Runs a NamModel at its native rate inside a host running at any rate.
// Reports an integer latency (0 when the rates match).
class NamRunner {
public:
    static constexpr int kChunk = 32;   // host samples per resampled hop (<= 128 model samples down to 11 kHz hosts)
    void prepare(double hostRate, int modelRate) {
        hostFs = int(std::lround(hostRate)); modelFs = modelRate;
        direct = hostFs == modelFs;
        latency_ = 0;
        if (!direct) {
            const double cutoff = 0.47 * std::min(hostFs, modelFs);
            up.init(hostFs, modelFs, 0.0, cutoff);
            const double hwUp = up.halfWidth();                          // host samples
            down.init(modelFs, hostFs, 0.0, cutoff);
            const double hwDown = down.halfWidth();                      // model samples
            const double ratio = double(hostFs) / modelFs;
            prefill = int(std::ceil(double(hostFs) / modelFs)) + 1;
            latency_ = int(std::ceil(hwUp + hwDown * ratio)) + prefill;
            const double dDown = (latency_ - prefill - hwUp) / ratio;       // >= hwDown
            up.init(hostFs, modelFs, hwUp, cutoff);
            down.init(modelFs, hostFs, dDown, cutoff);
        }
        fifo.assign(4096, 0.0f);
        reset();
    }
    int latency() const { return latency_; }
    void reset() {
        if (!direct) { up.reset(); down.reset(); }
        fr = fw = 0; for (int i = 0; i < prefill; ++i) fifoPush(0.0f);
    }
    // process n host samples through `net` (anything with process(in,out,n<=128)); net may be null (silence)
    template <class Net> void process(Net* net, const float* in, float* out, int n) {
        if (!direct && n > kChunk) {
            for (int p = 0; p < n; p += kChunk) process(net, in + p, out + p, std::min(kChunk, n - p));
            return;
        }
        if (direct) {
            for (int p = 0; p < n; p += NamModel::kMaxBlock) {
                const int m = std::min(n - p, NamModel::kMaxBlock);
                if (net) net->process(in + p, out + p, m); else std::fill(out + p, out + p + m, 0.0f);
            }
            return;
        }
        float mbuf[NamModel::kMaxBlock], ybuf[NamModel::kMaxBlock], hb[16];
        int m = 0;
        for (int i = 0; i < n; ++i) {
            float tmp[16]; const int k = up.push(in[i], tmp, 16);
            for (int j = 0; j < k && m < NamModel::kMaxBlock; ++j) mbuf[m++] = tmp[j];
        }
        if (m) { if (net) net->process(mbuf, ybuf, m); else std::fill(ybuf, ybuf + m, 0.0f); }
        for (int j = 0; j < m; ++j) { const int k = down.push(ybuf[j], hb, 16); for (int q = 0; q < k; ++q) fifoPush(hb[q]); }
        for (int i = 0; i < n; ++i) out[i] = fifoPop();
    }
private:
    int hostFs = 48000, modelFs = 48000, latency_ = 0, prefill = 0; bool direct = true;
    Resampler up, down;
    std::vector<float> fifo; int fr = 0, fw = 0;
    void fifoPush(float v) { fifo[size_t(fw)] = v; fw = (fw + 1) & 4095; }
    float fifoPop() { if (fr == fw) return 0.0f; const float v = fifo[size_t(fr)]; fr = (fr + 1) & 4095; return v; }
};

// ------------------------------------------------------------------ package
// Everything the audio thread needs for one loaded model, built off-thread.
struct NamPackage {
    std::string path;
    NamModel model;
    NamRunner runner;
    float normGain = 1.0f;          // brings the model's metadata loudness to kTargetLoudness
    static constexpr double kTargetLoudness = -18.0;
    bool load(const std::string& p, double hostRate) {
        path = p;
        if (!model.loadFile(p)) return false;
        normGain = model.info.hasLoudness ? float(std::pow(10.0, std::clamp(kTargetLoudness - model.info.loudness, -30.0, 30.0) / 20.0)) : 1.0f;
        prepare(hostRate);
        return true;
    }
    void prepare(double hostRate) {
        runner.prepare(hostRate, model.info.sampleRate);
        for (auto& s : model.subs) s.net->reset();
    }
};

// Metadata only (no network build): for showing a preset's model name.
inline bool peekInfo(const std::string& path, ModelInfo& info, std::string& error) {
    std::string data;
    if (!readFile(path, data)) { error = "cannot read file"; return false; }
    Json root; JsonParser jp;
    if (!jp.parse(data.data(), data.size(), root, error) || root.type != Json::Obj) { error = "not a valid .nam file"; return false; }
    info.arch = root.strOr("architecture", "");
    if (const Json* md = root.get("metadata"); md && md->type == Json::Obj) {
        info.name = md->strOr("name", "");
        std::string make = md->strOr("gear_make", ""), model = md->strOr("gear_model", "");
        info.gear = model.empty() ? make : (make.empty() || model.find(make) != std::string::npos ? model : make + " " + model);
    }
    return true;
}

} // namespace nam
} // namespace zdsp
