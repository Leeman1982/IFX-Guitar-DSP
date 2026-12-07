// Render the editor offscreen to a PPM: ui_snapshot out.ppm [scale] [hoverX hoverY]
#include "ui/Scene.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "ui.ppm";
    const float sc = argc > 2 ? float(std::atof(argv[2])) : 1.f;
    auto t0 = std::chrono::steady_clock::now();
    zui::Scene s; s.setScale(sc);
    auto t1 = std::chrono::steady_clock::now();
    if (argc > 4) { s.mouseMove(float(std::atof(argv[3])), float(std::atof(argv[4])), false); }
    // exercise a few interactions so the dynamic path is covered
    if (argc > 5) {
        const auto& k = s.ctls[std::atoi(argv[5])]; const zui::V2 w = s.xf(k.pedal).toWorld(k.pos);
        s.mouseDown(w.x, w.y, false, false); s.mouseMove(w.x, w.y - 60, false);
    }
    s.setMeter(1.0f);
    auto t2 = std::chrono::steady_clock::now();
    s.update();
    auto t3 = std::chrono::steady_clock::now();
    std::fprintf(stderr, "background %.0f ms, frame update %.1f ms\n",
                 std::chrono::duration<double, std::milli>(t1 - t0).count(), std::chrono::duration<double, std::milli>(t3 - t2).count());
    FILE* f = std::fopen(path, "wb"); std::fprintf(f, "P6 %d %d 255\n", s.width(), s.height());
    for (int i = 0; i < s.width() * s.height(); ++i) { uint32_t p = s.pixels()[i]; unsigned char c[3] = {uint8_t(p >> 16), uint8_t(p >> 8), uint8_t(p)}; std::fwrite(c, 1, 3, f); }
    std::fclose(f);
}
