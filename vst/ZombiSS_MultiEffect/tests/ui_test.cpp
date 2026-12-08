// Headless editor-scene checks: every control is reachable by the mouse at its own
// position, NAM buttons fire on release, switches toggle their parameters, and the
// NAM display repaints when its text changes.  ui_test  (exit code = failures)
#include "ui/Scene.hpp"
#include <cstdio>
#include <vector>
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
using namespace zui;
int main() {
    Scene s; s.setScale(1.f); s.update();
    std::vector<int> buttons; std::vector<std::pair<int, float>> edits; int begins = 0, ends = 0;
    s.onButton = [&](int id) { buttons.push_back(id); };
    s.performEdit = [&](int id, float v) { edits.push_back({id, v}); };
    s.beginEdit = [&](int) { ++begins; }; s.endEdit = [&](int) { ++ends; };
    auto at = [&](int c) { return s.xf(s.ctls[c].pedal).toWorld(s.ctls[c].pos); };
    // 1. hit test: each control is the one found at its own centre
    for (int c = 0; c < int(s.ctls.size()); ++c) { const V2 w = at(c); CHECK(s.hit(w) == c, "control %d (param %d) shadowed by %d", c, s.ctls[c].param, s.hit(w)); }
    // every control lies inside the window
    for (int c = 0; c < int(s.ctls.size()); ++c) { const V2 w = at(c); CHECK(w.x > 10 && w.y > 10 && w.x < Scene::LW - 10 && w.y < Scene::LH - 10, "control %d off-canvas", c); }
    auto find = [&](int param) { for (int c = 0; c < int(s.ctls.size()); ++c) if (s.ctls[c].param == param) return c; return -1; };
    for (int p : {int(BtnLoad), int(BtnEject), int(zombi::NamOn), int(zombi::NamPost), int(zombi::NamLite), int(zombi::NamInput), int(zombi::NamLevel)})
        CHECK(find(p) >= 0, "no control for %d", p);
    // 2. LOAD fires once, on release, only if the pointer is still over it
    { const V2 w = at(find(BtnLoad));
      s.mouseMove(w.x, w.y, false); s.mouseDown(w.x, w.y, false, false);
      CHECK(buttons.empty(), "button fired on press");
      s.mouseUp(); CHECK(buttons.size() == 1 && buttons[0] == BtnLoad, "LOAD did not fire on release");
      CHECK(edits.empty(), "button produced a parameter edit");
      buttons.clear();
      s.mouseDown(w.x, w.y, false, false); s.mouseMove(w.x + 200, w.y + 200, false); s.mouseUp();
      CHECK(buttons.empty(), "LOAD fired after the pointer left it"); }
    { const V2 w = at(find(BtnEject)); s.mouseMove(w.x, w.y, false); s.mouseDown(w.x, w.y, false, false); s.mouseUp();
      CHECK(buttons.size() == 1 && buttons[0] == BtnEject, "EJECT did not fire"); }
    // 3. wheel does nothing on buttons/switches, works on the NAM knobs
    { const V2 w = at(find(BtnLoad)); CHECK(!s.wheel(w.x, w.y, 1), "wheel consumed by a button"); }
    { const V2 w = at(find(zombi::NamPost)); CHECK(!s.wheel(w.x, w.y, 1), "wheel consumed by a switch"); }
    { edits.clear(); const V2 w = at(find(zombi::NamInput)); CHECK(s.wheel(w.x, w.y, 1) && !edits.empty() && edits.back().first == zombi::NamInput, "wheel on NAM INPUT"); }
    // 4. switches toggle with a full begin/perform/end gesture
    for (int p : {int(zombi::NamPost), int(zombi::NamLite), int(zombi::NamOn)}) {
        edits.clear(); begins = ends = 0;
        const float before = s.values[p]; const V2 w = at(find(p));
        s.mouseMove(w.x, w.y, false); s.mouseDown(w.x, w.y, false, false); s.mouseUp();
        CHECK(edits.size() == 1 && edits[0].first == p && edits[0].second == (before > 0.5f ? 0.f : 1.f), "switch %d did not toggle", p);
        CHECK(begins == 1 && ends == 1, "switch %d gesture %d/%d", p, begins, ends);
    }
    // 5. display text marks a repaint; identical text does not
    s.update();
    s.setNamText("Some model", "Some gear", false); CHECK(!s.update().empty(), "NAM text change not repainted");
    s.setNamText("Some model", "Some gear", false); CHECK(s.update().empty(), "identical NAM text repainted");
    s.setNamText(std::string(400, 'W'), "x", true); CHECK(!s.update().empty(), "long name");
    s.setNamText("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", "", false);
    CHECK(!s.update().empty(), "utf-8 name");
    // 6. rescale keeps working with the new pedal
    s.setScale(2.f); CHECK(s.width() == Canvas::devSize(Scene::LW, 2.f), "rescale");
    std::printf(fails ? "%d UI FAILURE(S)\n" : "ALL UI CHECKS PASSED\n", fails);
    return fails;
}
