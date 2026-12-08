// NAM player check: render raw float32 mono through src/dsp/Nam.hpp.
// usage: nam_parity model.nam in.f32 out.f32 [size 0..1] [block] [hostRate]
//   hostRate != model rate runs through the NamRunner resamplers.
#include "dsp/Nam.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <xmmintrin.h>
int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: nam_parity model.nam in.f32 out.f32 [size] [block] [hostRate]\n"); return 2; }
    if (!std::getenv("NO_FTZ")) _mm_setcsr(_mm_getcsr() | 0x8040);   // same FTZ/DAZ as the plugin
    zdsp::nam::NamModel m;
    if (!m.loadFile(argv[1])) { std::fprintf(stderr, "load failed: %s\n", m.error.c_str()); return 1; }
    const double size = argc > 4 ? std::atof(argv[4]) : 1.0;
    const int block = argc > 5 ? std::atoi(argv[5]) : 64;
    const double host = argc > 6 ? std::atof(argv[6]) : m.info.sampleRate;
    auto& net = *m.subs[size_t(m.indexForSize(size))].net;
    std::fprintf(stderr, "%s | %s | %zu submodel(s), using #%d: rf %d, %ld MAC/sample\n", m.info.name.c_str(), m.info.gear.c_str(),
                 m.subs.size(), m.indexForSize(size), net.receptiveField, net.macsPerSample());
    FILE* f = std::fopen(argv[2], "rb"); if (!f) return 1;
    std::vector<float> x; float v; while (std::fread(&v, 4, 1, f) == 1) x.push_back(v); std::fclose(f);
    std::vector<float> y(x.size());
    zdsp::nam::NamRunner run; run.prepare(host, m.info.sampleRate);
    net.reset();
    auto t0 = std::chrono::steady_clock::now();
    for (size_t p = 0; p < x.size(); p += size_t(block)) {
        const int n = int(std::min<size_t>(size_t(block), x.size() - p));
        if (host == m.info.sampleRate && block <= zdsp::nam::NamModel::kMaxBlock) net.process(&x[p], &y[p], n);
        else run.process(&net, &x[p], &y[p], n);
    }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::fprintf(stderr, "latency %d samples, %.2f%% of one core in real time\n", run.latency(), 100.0 * sec / (x.size() / host));
    FILE* g = std::fopen(argv[3], "wb"); std::fwrite(y.data(), 4, y.size(), g); std::fclose(g);
}
