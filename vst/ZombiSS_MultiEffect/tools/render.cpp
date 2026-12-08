// Offline renderer: render <in.wav> <out.wav> [Param=plainValue ...] [nam=model.nam]
// align=1 removes the reported latency so output lines up with the input.
// Reads 16/24-bit PCM or 32-bit float WAV (first channel), writes 32-bit float mono WAV.
#include "dsp/Rig.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <memory>

static bool readWav(const char* path, std::vector<float>& out, int& rate) {
    FILE* f = std::fopen(path, "rb"); if (!f) return false;
    std::vector<unsigned char> d; unsigned char tmp[65536]; size_t n;
    while ((n = std::fread(tmp, 1, sizeof tmp, f)) > 0) d.insert(d.end(), tmp, tmp + n);
    std::fclose(f);
    if (d.size() < 44 || std::memcmp(d.data(), "RIFF", 4) || std::memcmp(d.data() + 8, "WAVE", 4)) return false;
    int fmt = 0, ch = 0, bits = 0; size_t p = 12;
    while (p + 8 <= d.size()) {
        uint32_t sz; std::memcpy(&sz, &d[p + 4], 4);
        if (!std::memcmp(&d[p], "fmt ", 4)) {
            uint16_t v; std::memcpy(&v, &d[p + 8], 2); fmt = v; std::memcpy(&v, &d[p + 10], 2); ch = v;
            uint32_t r; std::memcpy(&r, &d[p + 12], 4); rate = int(r); std::memcpy(&v, &d[p + 22], 2); bits = v;
            if (fmt == 0xFFFE) { std::memcpy(&v, &d[p + 32], 2); fmt = v; }
        } else if (!std::memcmp(&d[p], "data", 4)) {
            size_t bps = bits / 8, frames = sz / (bps * ch);
            out.resize(frames);
            for (size_t i = 0; i < frames; ++i) {
                const unsigned char* s = &d[p + 8 + i * bps * ch];
                if (fmt == 3 && bits == 32) { float x; std::memcpy(&x, s, 4); out[i] = x; }
                else if (bits == 16) { int16_t x; std::memcpy(&x, s, 2); out[i] = x / 32768.0f; }
                else if (bits == 24) { int32_t x = (s[0] << 8) | (s[1] << 16) | (s[2] << 24); out[i] = (x >> 8) / 8388608.0f; }
                else return false;
            }
            return true;
        }
        p += 8 + sz + (sz & 1);
    }
    return false;
}

static void writeWav(const char* path, const std::vector<float>& x, int rate) {
    FILE* f = std::fopen(path, "wb");
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + uint32_t(x.size() * 4)); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(3); u16(1); u32(rate); u32(rate * 4); u16(4); u16(32);
    std::fwrite("data", 1, 4, f); u32(uint32_t(x.size() * 4)); std::fwrite(x.data(), 4, x.size(), f);
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: render in.wav out.wav [Name=plain ...]\n"); return 1; }
    std::vector<float> in; int rate = 0;
    if (!readWav(argv[1], in, rate)) { std::fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
    zdsp::Rig rig; rig.setDefaults();
    std::string namPath; bool align = false;
    for (int a = 3; a < argc; ++a) {
        std::string s = argv[a]; auto eq = s.find('='); if (eq == std::string::npos) continue;
        std::string name = s.substr(0, eq); double v = std::atof(s.c_str() + eq + 1);
        if (name == "rate") { rate = int(v); continue; }
        if (name == "nam") { namPath = s.substr(eq + 1); continue; }
        if (name == "align") { align = v != 0; continue; }
        bool found = false;
        for (int i = 0; i < zombi::ParamCount; ++i)
            if (name == zombi::params()[i].title) { rig.values[i] = float(zombi::params()[i].toNorm(v)); found = true; }
        if (!found) { std::fprintf(stderr, "unknown parameter '%s'\n", name.c_str()); return 1; }
    }
    std::unique_ptr<zdsp::nam::NamPackage> pkg;
    if (!namPath.empty()) {
        pkg = std::make_unique<zdsp::nam::NamPackage>();
        if (!pkg->load(namPath, rate)) { std::fprintf(stderr, "NAM load failed: %s\n", pkg->model.error.c_str()); return 1; }
        rig.setNamNow(pkg.get());
    }
    rig.prepare(rate);
    const int lat = align ? rig.latencySamples() : 0;
    in.resize(in.size() + size_t(lat), 0.0f);
    std::vector<float> out(in.size());
    for (size_t i = 0; i < in.size(); i += zdsp::Rig::kMaxBlock) {
        int n = int(std::min<size_t>(zdsp::Rig::kMaxBlock, in.size() - i));
        rig.process(&in[i], &out[i], n);
    }
    out.erase(out.begin(), out.begin() + lat);
    rig.setNamNow(nullptr);
    writeWav(argv[2], out, rate);
    return 0;
}
