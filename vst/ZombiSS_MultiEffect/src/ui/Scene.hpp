// The editor scene: a pedal board on a filthy rehearsal-room floor.
// Platform independent: the host window only blits `pixels()` and forwards mouse events.
#pragma once
#include "Art.hpp"
#include "../Params.hpp"
#include <functional>
#include <array>
#include <memory>
#include <mutex>
#include <thread>

namespace zui {
using namespace zombi;

enum class Kind { Knob, Slider, Stomp, Toggle, Button };
enum ButtonId { BtnLoad = -10, BtnEject = -11 };  // Ctl::param of a Button (not a parameter)
constexpr int kNamPedal = 6;
enum KnobStyle { Davies, Chicken, Cream, Silver };

struct PedalDef {
    const char* name; const char* sub; float cx, cy, w, h, deg;
    Col body, ink, accent, led; int style; int onParam; bool rightInLeftOut = true;
};
struct Ctl { int param; Kind kind; int pedal; V2 pos; float r; };  // pos in pedal-local coords

class Scene {
public:
    static constexpr int LW = 1180, LH = 680;
    std::array<float, ParamCount> values{};
    float meter = 0;  // input peak 0..1 (normalized dBFS meter value)
    std::function<void(int)> beginEdit, endEdit;
    std::function<void(int, float)> performEdit;
    std::function<void(int)> onButton;   // BtnLoad / BtnEject, fired on release

    Scene() {
        for (int i = 0; i < ParamCount; ++i) values[i] = float(params()[i].defNorm());
        buildLayout();
    }
    float scale() const { return bg.scale; }
    int width() const { return bg.W; }
    int height() const { return bg.H; }
    const uint32_t* pixels() const { return out.data(); }

    void setScale(float s) {
        s = std::clamp(s, 0.5f, 4.f);
        if (!out.empty() && std::fabs(s - bg.scale) < 1e-3f) return;
        bg.scale = s; bg.W = Canvas::devSize(LW, s); bg.H = Canvas::devSize(LH, s); bg.clip = {0, 0, bg.W, bg.H};  // geometry only, no pixels
        fr = bg;
        packed = backgroundFor(s);
        out = *packed;
        dirty.clear();
        for (int c = 0; c < int(ctls.size()); ++c) markCtl(c);
        for (int p = 0; p < int(pedals.size()); ++p) dirty.push_back(ledRect(p));
        dirty.push_back(lcdRect());
        update();
    }
    // host-side value updates (automation, preset load)
    void setValue(int id, float v) {
        if (id < 0 || id >= ParamCount || std::fabs(values[id] - v) < 1e-6f) return;
        values[id] = v; markParam(id);
    }
    // NAM slot display: line 1 = model name (or status), line 2 = detail
    void setNamText(const std::string& l1, const std::string& l2, bool error) {
        if (l1 == namLine1 && l2 == namLine2 && error == namError) return;
        namLine1 = l1; namLine2 = l2; namError = error;
        if (!out.empty()) dirty.push_back(lcdRect());
    }
    void setMeter(float m) {
        const bool was = meter > 0.97f, now = m > 0.97f;
        meter = m; if (was != now) markParam(-2);
    }
    // Re-render dirty parts. Returns device-pixel rect to repaint (empty if none).
    IRect update() {
        IRect all;
        std::vector<IRect> list; list.swap(dirty);
        for (IRect r : list) {
            r = intersect(r, {0, 0, bg.W, bg.H}); if (r.empty()) continue;
            fr.setRegion(r); fr.loadFrom(packed->data()); drawDynamic(r); fr.toBGRA(out.data());
            all = unite(all, r);
        }
        return all;
    }

    // ---------------------------------------------------------- input (logical coordinates)
    void mouseDown(float x, float y, bool fine, bool dbl) {
        const int c = hit({x, y});
        if (c < 0) return;
        const Ctl& k = ctls[c];
        if (k.kind == Kind::Button) { pressed = c; markCtl(c); return; }
        if (k.kind == Kind::Stomp || k.kind == Kind::Toggle) {
            if (k.kind == Kind::Stomp) { pressed = c; markCtl(c); }
            set(k.param, values[k.param] > 0.5f ? 0.f : 1.f, true);
            return;
        }
        if (dbl) { set(k.param, float(params()[k.param].defNorm()), true); return; }
        drag = c; dragY = y; dragV = values[k.param]; fineDrag = fine;
        if (beginEdit) beginEdit(k.param);
        showBubble(c);
        if (k.kind == Kind::Slider) {   // click on the slider track jumps there
            const float v = sliderValueAt(k, {x, y});
            if (std::fabs(v - values[k.param]) > 0.06f) { dragV = v; apply(k.param, v); }
        }
    }
    void mouseMove(float x, float y, bool fine) {
        if (drag >= 0) {
            const Ctl& k = ctls[drag];
            if (fine != fineDrag) { dragV = values[k.param]; dragY = y; fineDrag = fine; }
            const float range = k.kind == Kind::Slider ? 78.f : 220.f;
            const float v = clamp01(dragV + (dragY - y) / range * (fine ? 0.15f : 1.f));
            apply(k.param, v); showBubble(drag);
            return;
        }
        const int c = hit({x, y});
        if (c != hover) { hover = c; if (c >= 0 && continuous(ctls[c].kind)) showBubble(c); else hideBubble(); }
    }
    void mouseUp() {
        if (drag >= 0) { if (endEdit) endEdit(ctls[drag].param); drag = -1; }
        if (pressed >= 0) {
            const int c = pressed; markCtl(c); pressed = -1;
            if (ctls[c].kind == Kind::Button && hover == c && onButton) onButton(ctls[c].param);
        }
        if (hover < 0) hideBubble();
    }
    void mouseLeave() { if (drag < 0) { hover = -1; hideBubble(); } }
    bool wheel(float x, float y, float steps) {
        const int c = hit({x, y});
        if (c < 0 || !continuous(ctls[c].kind)) return false;
        set(ctls[c].param, clamp01(values[ctls[c].param] + steps * 0.02f), true);
        showBubble(c);
        return true;
    }
    bool dragging() const { return drag >= 0; }

    // ---------------------------------------------------------- layout (public for tests)
    std::vector<PedalDef> pedals;
    std::vector<Ctl> ctls;
    int hit(V2 w) const {
        for (int i = int(ctls.size()) - 1; i >= 0; --i) {
            const Ctl& k = ctls[i];
            const V2 p = xf(k.pedal).toLocal(w);
            if (k.kind == Kind::Slider) {
                if (std::fabs(p.x - k.pos.x) < 7.5f && p.y > k.pos.y - 44 && p.y < k.pos.y + 44) return i;
            } else if (len(p - k.pos) < k.r + 4) return i;
        }
        return -1;
    }
    static bool continuous(Kind k) { return k == Kind::Knob || k == Kind::Slider; }
    int master() const { return int(pedals.size()) - 1; }
    Xf xf(int pedal) const { const PedalDef& p = pedals[pedal]; return Xf::at(p.cx, p.cy, p.deg); }

private:
    Canvas bg, fr;  // bg: geometry/bounds helper only; fr: scratch for dirty rects
    std::shared_ptr<const std::vector<uint32_t>> packed;  // static background, shared between editors
    std::vector<uint32_t> out;
    std::vector<IRect> dirty;
    // Paint the static background in parallel bands; cache the result per scale.
    std::shared_ptr<const std::vector<uint32_t>> backgroundFor(float s) {
        static std::mutex m; static std::shared_ptr<const std::vector<uint32_t>> cache; static float cacheScale = -1;
        std::lock_guard<std::mutex> lock(m);
        if (cache && std::fabs(cacheScale - s) < 1e-3f) return cache;
        auto img = std::make_shared<std::vector<uint32_t>>(size_t(bg.W) * bg.H, 0u);
        const int n = std::clamp(int(std::thread::hardware_concurrency()), 1, 16);
        std::vector<std::thread> pool;
        for (int t = 0; t < n; ++t) {
            pool.emplace_back([&, t] {
                Canvas band; band.scale = s; band.W = bg.W; band.H = bg.H;
                // interleaved bands so threads get similar amounts of detail
                const int rows = 32;
                for (int y0 = t * rows; y0 < bg.H; y0 += n * rows) {
                    band.setRegion({0, y0, bg.W, std::min(bg.H, y0 + rows)});
                    paintBackground(band);
                    band.toBGRA(img->data());
                }
            });
        }
        for (auto& th : pool) th.join();
        cache = img; cacheScale = s;
        return cache;
    }
    std::string namLine1 = "NO MODEL LOADED", namLine2 = "LOAD a .nam capture (WaveNet)"; bool namError = false;
    int drag = -1, hover = -1, pressed = -1, bubble = -1; float dragY = 0, dragV = 0; bool fineDrag = false;
    IRect bubbleRect;

    void set(int id, float v, bool gesture) {
        if (gesture && beginEdit) beginEdit(id);
        apply(id, v);
        if (gesture && endEdit) endEdit(id);
    }
    void apply(int id, float v) {
        if (std::fabs(values[id] - v) < 1e-7f) return;
        values[id] = v; markParam(id);
        if (performEdit) performEdit(id, v);
    }
    // dirty tracking -----------------------------------------------------------
    IRect ctlRect(int c) const {
        const Ctl& k = ctls[c];
        const float pad = k.kind == Kind::Stomp ? 40.f : k.kind == Kind::Slider ? 10.f : k.r + 12.f;
        const float hy = k.kind == Kind::Slider ? 50.f : pad;
        const Xf T = xf(k.pedal);
        return bg.bounds(T, k.pos.x - pad, k.pos.y - hy, k.pos.x + pad, k.pos.y + hy + (k.kind == Kind::Stomp ? 0 : 0));
    }
    void markCtl(int c) { dirty.push_back(ctlRect(c)); }
    void markParam(int id) {
        for (int c = 0; c < int(ctls.size()); ++c) {
            const Ctl& k = ctls[c];
            if (k.param == id || (id == -2 && k.param == Bypass)) markCtl(c);
            // the LED of a pedal is drawn with its stomp; on/off also affects the glow
        }
        for (int p = 0; p < int(pedals.size()); ++p)
            if (pedals[p].onParam == id || id == Bypass) dirty.push_back(ledRect(p));
        if (id == -2) dirty.push_back(ledRect(master()));
        if (bubble >= 0 && ctls[bubble].param == id) showBubble(bubble);
    }
    IRect ledRect(int p) const {
        const PedalDef& d = pedals[p]; const V2 l = ledPos(p);
        (void)d; return bg.bounds(xf(p), l.x - 40, l.y - 40, l.x + 40, l.y + 40);
    }
    // NAM LCD window, pedal-local
    static constexpr float kLcdX0 = -150, kLcdY0 = -21, kLcdX1 = 10, kLcdY1 = 11;
    IRect lcdRect() const { return bg.bounds(xf(kNamPedal), kLcdX0 - 2, kLcdY0 - 2, kLcdX1 + 2, kLcdY1 + 2); }
    void showBubble(int c) {
        dirty.push_back(bubbleRect); bubble = c; bubbleRect = computeBubbleRect(c); dirty.push_back(bubbleRect);
    }
    void hideBubble() { if (bubble >= 0) { dirty.push_back(bubbleRect); bubble = -1; bubbleRect = {}; } }
    V2 bubbleAnchor(int c) const {
        const Ctl& k = ctls[c];
        V2 p = k.pos; p.y -= (k.kind == Kind::Slider ? 52.f : k.r + 14.f);
        return xf(k.pedal).toWorld(p);
    }
    IRect computeBubbleRect(int c) const {
        const V2 a = bubbleAnchor(c);
        return bg.toPixels(a.x - 70, a.y - 26, a.x + 70, a.y + 6);
    }
    float sliderValueAt(const Ctl& k, V2 w) const {
        const V2 p = xf(k.pedal).toLocal(w);
        return clamp01(0.5f - (p.y - k.pos.y) / 78.f);
    }
    V2 ledPos(int p) const {
        const PedalDef& d = pedals[p];
        if (p == master()) return {d.w * 0.5f - 26.f, -d.h * 0.5f + 22.f};  // master: ACTIVE led
        if (p == kNamPedal) return {135.f, -30.f};
        if (p == 2 || p == 3) return {-58.f, d.h * 0.5f - 34.f};                         // amp / EQ: beside the switch
        return {0, 8};
    }

    // ---------------------------------------------------------- layout
    void addKnob(int pedal, int param, float x, float y, float r) { ctls.push_back({param, Kind::Knob, pedal, {x, y}, r}); }
    void buildLayout() {
        //               name             sub                      cx    cy   w    h    deg    body                     ink                      accent                   led
        // Signal runs right to left, like a real board (inputs on the right side).
        pedals.push_back({"GRAVE GATE",   "NOISE GATE",            1085, 352, 112, 206, -2.6f, Col::hex(0x1b1b1d), Col::hex(0xe9e6dc), Col::hex(0x8fd320), Col::hex(0x9dff3a), Davies, GateOn});
        pedals.push_back({"SCREAMING",    "CORPSE  OVERDRIVE",     933, 343, 112, 206, 1.7f,  Col::hex(0x55612b), Col::hex(0xf1e9cf), Col::hex(0xe8d9a0), Col::hex(0xff3b24), Davies, TsOn});
        pedals.push_back({"DEADHEAD 100", "AMP IN A BOX  PRE-CAB", 713, 354, 248, 212, -0.9f, Col::hex(0x16120f), Col::hex(0xf4efe6), Col::hex(0xb31e1e), Col::hex(0xff3b24), Chicken, AmpOn});
        pedals.push_back({"BUTCHER",      "10-BAND GRAPHIC EQ",    446, 342, 206, 212, 1.1f,  Col::hex(0xb9bab4), Col::hex(0x141414), Col::hex(0xd02a1e), Col::hex(0xff3b24), Silver, EqOn});
        pedals.push_back({"DROWNED",      "CHORUS",                247, 357, 112, 206, -2.2f, Col::hex(0x1d6b74), Col::hex(0xf2f4ef), Col::hex(0x9be3e6), Col::hex(0x47e9ff), Cream, ChOn});
        pedals.push_back({"CRYPT ECHO",   "ANALOG VOICE DELAY",    95,  345, 112, 206, 2.4f,  Col::hex(0x3b2858), Col::hex(0xece3f7), Col::hex(0xb497e8), Col::hex(0xc06bff), Davies, DlOn});
        pedals.push_back({"BRAIN JAR",    "NEURAL AMP",            640, 112, 330, 112, -1.3f, Col::hex(0x2b1d24), Col::hex(0xf1e6e9), Col::hex(0xff86ad), Col::hex(0xff4f9a), Davies, NamOn});
        pedals.push_back({"ZOMBI SS",     "MASTER",                985, 118, 250, 108, 1.2f,  Col::hex(0x121214), Col::hex(0xeae6dd), Col::hex(0xff2e88), Col::hex(0x22e5da), Davies, -1});
        // knobs (pedal-local coordinates; y down; pedals are centred on 0,0)
        addKnob(0, GateThresh, -28, -66, 14); addKnob(0, GateRelease, 28, -66, 14);
        addKnob(1, TsLevel, -30, -66, 14); addKnob(1, TsDrive, 30, -66, 14); addKnob(1, TsTone, 0, -30, 10);
        ctls.push_back({TsClip, Kind::Toggle, 1, {-34, -4}, 11});
        const int ampK[6] = {AmpGain, AmpBass, AmpMid, AmpTreble, AmpPresence, AmpVolume};
        for (int i = 0; i < 6; ++i) addKnob(2, ampK[i], -97.5f + 39 * i, -52, 13);
        for (int i = 0; i < 11; ++i) ctls.push_back({Eq31 + i, Kind::Slider, 3, {-84.f + 16.6f * i + (i == 10 ? 4.f : 0.f), -36}, 7});
        addKnob(4, ChRate, -30, -66, 14); addKnob(4, ChDepth, 30, -66, 14); addKnob(4, ChMix, 0, -30, 10);
        addKnob(5, DlTime, -30, -66, 14); addKnob(5, DlFeedback, 30, -66, 14); addKnob(5, DlMix, 0, -30, 10);
        // NAM slot (index kNamPedal)
        addKnob(kNamPedal, NamInput, 40, -22, 13); addKnob(kNamPedal, NamLevel, 86, -22, 13);
        ctls.push_back({BtnLoad, Kind::Button, kNamPedal, {-128, 33}, 16});
        ctls.push_back({BtnEject, Kind::Button, kNamPedal, {-86, 33}, 16});
        ctls.push_back({NamPost, Kind::Toggle, kNamPedal, {-20, 33}, 11});
        ctls.push_back({NamLite, Kind::Toggle, kNamPedal, {62, 33}, 11});
        ctls.push_back({NamOn, Kind::Stomp, kNamPedal, {135, 18}, 16});
        const int M = int(pedals.size()) - 1;
        addKnob(M, InputTrim, -88, 4, 14); addKnob(M, OutputLevel, -38, 4, 14);
        for (int p = 0; p < 6; ++p) ctls.push_back({pedals[p].onParam, Kind::Stomp, p, {0, pedals[p].h * 0.5f - 34.f}, 16});
        ctls.push_back({Bypass, Kind::Stomp, M, {62, 10}, 16});
    }

    // ---------------------------------------------------------- background
    void paintBackground(Canvas& cv) const {
        cv.resetClip();
        Rng rng(1984);
        std::vector<Stain> stains;
        const V2 sc[] = {{190, 580}, {800, 580}, {1040, 630}, {440, 150}, {80, 130}, {630, 490}, {1120, 210}, {350, 620}};
        for (int i = 0; i < 8; ++i) stains.push_back({sc[i], rng.range(40, 95), rng.range(0.12f, 0.3f), uint32_t(100 + i),
                                                      i % 3 ? Col(0.09f, 0.075f, 0.05f) : Col(0.06f, 0.06f, 0.06f)});
        paintFloor(cv, LW, LH, stains);
        for (int i = 0; i < 5; ++i) { Rng r(77 + i); paintCrack(cv, r, {rng.range(0, LW), rng.range(0, LH)}, rng.range(0, 6.28f), int(rng.range(18, 45))); }
        // painted line remnant (old stage marking)
        paintTape(cv, {590, 664}, -0.6f, 1400, 22, Col(0.55f, 0.47f, 0.18f), 5, 0.35f);
        // ash smudges and debris that sit under the board
        for (int i = 0; i < 9; ++i) paintAsh(cv, {rng.range(30, LW - 30), rng.range(470, LH - 20)}, rng.range(10, 26), 300 + i);
        paintCanSide(cv, {1080, 600}, -12, 1.0f, 41, Col(0.62f, 0.07f, 0.06f), "DEAD MAN'S");
        paintCanSide(cv, {330, 74}, 168, 0.0f, 43, Col(0.07f, 0.16f, 0.42f), "GRAVEDIGGER");
        paintCanTop(cv, {66, 612}, 20, 47);
        paintSetlist(cv);
        paintString(cv, {620, 565}, 1.45f, 9);
        paintPick(cv, {880, 615}, 28, Col(0.95f, 0.45f, 0.08f));
        paintPick(cv, {560, 206}, -40, Col(0.2f, 0.2f, 0.22f));
        // cigarette butts everywhere
        const float butts[][3] = {{495, 540, 30}, {530, 556, 110}, {760, 530, -20}, {800, 660, 60}, {965, 535, 170}, {1150, 495, 80},
                                  {390, 522, -60}, {255, 492, 15}, {60, 490, 95}, {160, 660, -30}, {690, 628, 140}, {650, 196, -15},
                                  {745, 168, 75}, {490, 212, 200}, {135, 212, -80}, {1150, 660, 20}, {930, 660, -110}, {420, 650, 45}};
        for (int i = 0; i < 18; ++i) { Rng r(500 + i); paintButt(cv, {butts[i][0], butts[i][1]}, butts[i][2], r.range(36, 46), r.range(-3, 3), 600 + i); }
        paintSticker(cv);
        paintCables(cv, true);   // cable runs under the pedals
        for (int p = 0; p < int(pedals.size()); ++p) paintPedalBody(cv, p);
        paintCables(cv, false);  // plugs on top of the jacks
        // gaffer tape holding the guitar cable and the output cable down
        paintTape(cv, {1158, 445}, 82, 60, 30, Col(0.16f, 0.16f, 0.17f), 61);
        paintTape(cv, {22, 445}, 95, 64, 30, Col(0.16f, 0.16f, 0.17f), 62);
        paintTape(cv, {590, 632}, 3, 250, 30, Col(0.15f, 0.15f, 0.16f), 63);
        cv.text(Xf::at(590, 632, 3), 0, 6, 15, Italic, "ZOMBI SS RIG 2.1 - DON'T TOUCH", Col(0.92f, 0.92f, 0.88f, 0.82f), 0.5f, 0.02f);
    }
    void paintSetlist(Canvas& cv) const {
        const Xf T = Xf::at(262, 580, -7);
        auto D = [](V2 p) { return sdRoundRect(p, 112, 72, 1.5f); };
        dropShadow(cv, T, -118, -78, 118, 78, D, 3.f, 4.f, 0.45f);
        cv.shape(T, -114, -74, 114, 74, D, [&](V2 p, float) {
            const float n = fbm(p.x * 0.03f, p.y * 0.03f, 71, 4);
            Col c = Col(0.86f, 0.84f, 0.77f) * (0.86f + 0.16f * n);
            if (std::fabs(p.x + 8) < 1.2f) c = c * 0.86f;  // fold crease
            const float ring = std::fabs(len(p - V2{62, 30}) - 26);
            if (ring < 3.5f) c = mix(c, Col(0.55f, 0.38f, 0.2f), 0.35f * (1 - ring / 3.5f));  // beer ring
            const float dirt = fbm(p.x * 0.08f, p.y * 0.08f, 73, 3);
            return mix(c, Col(0.4f, 0.35f, 0.28f), clamp01((dirt - 0.62f) * 2.5f));
        });
        const char* lines[] = {"SETLIST", "1. GRAVEYARD SHIFT", "2. ROT IN THE PIT", "3. ACID BATH", "4. CHAINSAW SUNDAY", "5. ZOMBI SS  (FAST!!)"};
        const Col ink(0.08f, 0.08f, 0.1f, 0.88f);
        cv.text(T, -96, -46, 17, Italic, lines[0], ink, 0, 0.04f);
        for (int i = 1; i < 6; ++i) cv.text(T.then(-96, -24 + 17.5f * i - 17.5f, 0.6f * ((i * 37) % 5 - 2)), 0, 0, 12.5f, Italic, lines[i], ink, 0, 0.02f);
        paintTape(cv, T.toWorld({-100, -70}), -40, 46, 16, Col(0.85f, 0.78f, 0.55f), 81, 0.75f);
        paintTape(cv, T.toWorld({104, 66}), -30, 46, 16, Col(0.85f, 0.78f, 0.55f), 82, 0.75f);
    }
    void paintSticker(Canvas& cv) const {
        const Xf T = Xf::at(150, 110, -6);
        auto D = [](V2 p) { return sdRoundRect(p, 128, 50, 8); };
        dropShadow(cv, T, -132, -54, 132, 54, D, 1.5f, 2.f, 0.4f);
        cv.shape(T, -130, -52, 130, 52, D, [&](V2 p, float d) {
            const float wear = fbm(p.x * 0.06f, p.y * 0.06f, 91, 4);
            Col c = Col(0.05f, 0.05f, 0.06f) * (0.9f + 0.2f * wear);
            if (d > -2.5f) c = Col(0.75f, 0.75f, 0.72f);   // white die-cut border
            c.a = wear > 0.74f ? 0.35f : 1.f;                // scuffed through
            return c;
        });
        const Col pink = Col::hex(0xff2e88), cyan = Col::hex(0x22e5da);
        // drips under the logo
        Rng r(5);
        for (int i = 0; i < 14; ++i) {
            const float x = -104 + i * 15.5f + r.range(-4, 4), l = r.range(4, 22), w = r.range(1.6f, 3.2f);
            cv.shape(T, x - 5, -4, x + 5, 30, [&](V2 p) { return sdSegment(p, {x, 2}, {x, 2 + l}, w); }, [&](V2, float) { return pink * 0.85f; });
        }
        cv.text(T, 2, 8, 50, Black, "ZOMBI SS", pink, 0.5f, -0.01f);
        cv.text(T, 2, 36, 12, Bold, "REHEARSAL ROOM RIG", cyan, 0.5f, 0.32f);
        // scuff the print with the same wear mask
        cv.shape(T, -128, -50, 128, 50, D, [&](V2 p, float) {
            const float wear = fbm(p.x * 0.06f, p.y * 0.06f, 91, 4);
            const float g = fbm(p.x * 0.5f, p.y * 0.5f, 92, 2);
            return Col(0.06f, 0.06f, 0.07f, clamp01((wear - 0.66f) * 4.f) * 0.8f + (g > 0.8f ? 0.3f : 0.f));
        });
    }
    // jacks: input on the right side, output on the left (signal flows right to left)
    V2 jackIn(int p) const { const PedalDef& d = pedals[p]; return {d.w * 0.5f, -d.h * 0.5f + 52}; }
    V2 jackOut(int p) const { const PedalDef& d = pedals[p]; return {-d.w * 0.5f, -d.h * 0.5f + 52}; }
    V2 jackDc(int p) const { const PedalDef& d = pedals[p]; return {0, -d.h * 0.5f}; }
    void paintCables(Canvas& cv, bool runs) const {
        auto W = [&](int p, V2 l) { return xf(p).toWorld(l); };
        if (runs) {
            // guitar in (from right edge) -> gate input
            {
                Cable c; c.r = 5.2f; const V2 a = W(0, jackIn(0) + V2{20, 0});
                c.pts = bezier({LW + 30.f, 520}, {LW - 10.f, 490}, {a.x + 60, a.y + 40}, a, 40); paintCable(cv, c);
            }
            // patch cables between pedals (out of p into in of p+1)
            for (int p = 0; p < 5; ++p) {
                Cable c; c.r = 3.6f; c.col = p % 2 ? Col(0.07f, 0.07f, 0.075f) : Col(0.32f, 0.05f, 0.05f);
                const V2 a = W(p, jackOut(p) + V2{-20, 0}), b = W(p + 1, jackIn(p + 1) + V2{20, 0});
                const float sag = 20.f + 6.f * (p % 3);
                c.pts = bezier(a, a + V2{-10, sag}, b + V2{10, sag}, b, 30); paintCable(cv, c);
            }
            // delay out -> left edge ("to the IR")
            {
                Cable c; c.r = 5.2f; const V2 a = W(5, jackOut(5) + V2{-20, 0});
                c.pts = bezier(a, a + V2{-30, 40}, {20, 530}, {-30.f, 490}, 40); paintCable(cv, c);
            }
            // DC daisy chain from the master brick
            {
                Cable c; c.r = 1.9f; c.col = Col(0.05f, 0.05f, 0.05f);
                const int M = master();
                V2 prev = W(M, {-pedals[M].w * 0.5f, 30});
                for (int i = 0; i < M; ++i) {   // master -> NAM slot -> floor pedals right to left
                    const int p = i == 0 ? kNamPedal : i - 1;
                    const V2 b = W(p, jackDc(p) + V2{0, -12});
                    c.pts = bezier(prev, prev + V2{-20, 40}, b + V2{20, -35}, b, 30); paintCable(cv, c); prev = b;
                }
            }
            return;
        }
        for (int p = 0; p < master(); ++p) {
            if (p != kNamPedal) {   // the NAM slot is an internal stage: power only
                paintPlug(cv, xf(p), jackIn(p), 1.f);
                paintPlug(cv, xf(p), jackOut(p), -1.f);
            }
            // DC barrel plug at the top edge
            const Xf T = xf(p).then(jackDc(p).x, jackDc(p).y);
            auto D = [](V2 q) { return sdRoundRect(q - V2{0, -9}, 5, 9, 2.5f); };
            dropShadow(cv, T, -8, -22, 8, 4, D, 2, 2.5f, 0.5f);
            cv.shape(T, -8, -20, 8, 2, D, [](V2 q, float) { const float v = 0.1f + 0.06f * clamp01(-q.x / 5 + 0.5f); return Col(v, v, v); });
        }
    }

    // ---------------------------------------------------------- pedal enclosure (static parts)
    void paintPedalBody(Canvas& cv, int idx) const {
        const PedalDef& P = pedals[idx];
        const Xf T = xf(idx);
        const float hw = P.w * 0.5f, hh = P.h * 0.5f, rad = idx == master() || idx == kNamPedal ? 9.f : 12.f;
        auto D = [&](V2 p) { return sdRoundRect(p, hw, hh, rad); };
        dropShadow(cv, T, -hw - 6, -hh - 6, hw + 6, hh + 6, D, 9.f, 11.f, 0.7f);
        dropShadow(cv, T, -hw - 2, -hh - 2, hw + 2, hh + 2, D, 2.5f, 2.5f, 0.6f);
        const uint32_t seed = 1000 + idx * 17;
        const bool amp = idx == 2, eq = idx == 3;
        cv.shape(T, -hw - 1, -hh - 1, hw + 1, hh + 1, D, [&](V2 p, float d) {
            Col c = P.body;
            if (amp) {  // tolex texture
                const float t = fbm(p.x * 0.45f, p.y * 0.45f, seed, 3);
                c = c * (0.75f + 0.55f * t);
            } else if (eq) {  // hammered/brushed silver
                const float brush = vnoise(p.x * 0.05f, p.y * 3.f, seed);
                c = c * (0.88f + 0.14f * brush);
            } else {
                c = c * (0.93f + 0.12f * fbm(p.x * 0.05f, p.y * 0.05f, seed, 3));
                c = c * (0.97f + 0.06f * (rnd2(int(p.x * 3), int(p.y * 3), seed) - 0.5f));  // powder-coat grain
            }
            // gentle top-to-bottom light falloff
            c = c * (1.06f - 0.12f * (p.y / P.h + 0.5f));
            // bevel lighting
            if (d > -6.f) {
                const V2 n = sdfNormal(D, p);
                const float k = (1.f + d / 6.f);
                const float l = -(n.x * kLight.x + n.y * kLight.y);
                c = c * (1.f + 0.55f * l * k);
                if (d > -1.3f) c = c * 0.7f;
            }
            // chipped paint exposing aluminium, worst near edges
            // edge wear + the odd ding (not on tolex or bare metal)
            const float chip = 0.55f * fbm(p.x * 0.13f, p.y * 0.13f, seed + 1, 4) + 0.45f * smooth(-9.f, -1.f, d);
            const float ding = vnoise(p.x * 0.35f, p.y * 0.35f, seed + 7);
            if (!eq && !amp && (chip > 0.76f || ding > 0.985f)) {
                const float bare = vnoise(p.x * 0.8f, p.y * 0.8f, seed + 2);
                const float k = std::max(clamp01((chip - 0.76f) * 14.f), clamp01((ding - 0.985f) * 120.f));
                c = mix(c, Col(0.62f, 0.62f, 0.6f) * (0.8f + 0.3f * bare), k);
            }
            // grime
            const float g = fbm(p.x * 0.025f, p.y * 0.025f, seed + 3, 3);
            c = mix(c, Col(0.12f, 0.1f, 0.08f), clamp01((g - 0.5f) * 0.8f) * 0.45f + smooth(-10.f, 0.f, d) * 0.18f);
            return c;
        });
        // scratches
        Rng r(seed);
        for (int i = 0; i < 9; ++i) {
            const V2 a = {r.range(-hw + 10, hw - 10), r.range(-hh + 10, hh - 10)};
            const float ang = r.range(0, 6.28f), l = r.range(6, 28);
            const V2 b = a + V2{std::cos(ang) * l, std::sin(ang) * l};
            const float wdt = r.range(0.25f, 0.6f);
            cv.shape(T, std::min(a.x, b.x) - 2, std::min(a.y, b.y) - 2, std::max(a.x, b.x) + 2, std::max(a.y, b.y) + 2,
                     [&](V2 p) { return sdSegment(p, a, b, wdt); }, [&](V2, float) { return Col(0.75f, 0.75f, 0.72f, eq ? 0.18f : 0.3f); });
        }
        if (amp) paintAmpPanel(cv, T, P);
        if (idx == master()) paintMasterPanel(cv, T, P);
        if (idx == kNamPedal) paintNamPanel(cv, T, P);
        if (idx == 1) {   // Screamer clip switch legends
            cv.text(T, -34 - 7, -12, 5.8f, Bold, "TS", P.ink.withA(0.8f), 0.5f, 0.1f);
            cv.text(T, -34 + 7, -12, 5.8f, Bold, "SD", P.ink.withA(0.8f), 0.5f, 0.1f);
        }
        // markings around knobs
        for (const Ctl& k : ctls) {
            if (k.pedal != idx) continue;
            if (k.kind == Kind::Knob) paintKnobScale(cv, T, k, P.ink);
            if (k.kind == Kind::Slider) paintSliderSlot(cv, T, k, P);
            if (k.kind == Kind::Stomp) paintStompBase(cv, T, k);
        }
        // LED bezel (dynamic lens drawn later)
        const V2 l = ledPos(idx);
        cv.shape(T, l.x - 9, l.y - 9, l.x + 9, l.y + 9, [&](V2 p) { return len(p - l) - 6.2f; },
                 [&](V2 p, float d) { const float v = 0.5f + 0.35f * clamp01(-(p.y - l.y) / 6.f) + 0.2f * smooth(-1.5f, 0, d); return Col(v, v, v * 0.97f); });
        // names
        if (idx < 6 && !amp) {   // the six floor pedals
            const float ny = eq ? hh - 94.f : 16.f;
            const float sz = std::strlen(P.name) > 9 ? 16.f : 19.f;
            cv.text(T, 0, ny + 18, sz, Black, P.name, P.ink, 0.5f, 0.02f);
            cv.text(T, 0, ny + 31, 7.5f, Bold, P.sub, P.accent, 0.5f, 0.22f);
        }
        // tiny IN/OUT stencils near jacks
        if (idx < 6) {
            // printed vertically along the edge, next to each jack
            const float jy = jackIn(idx).y;
            cv.text(T.then(hw - 3.f, jy, -90), 0, 0, 5.8f, Bold, "IN", P.ink.withA(0.65f), 0.5f, 0.12f);
            cv.text(T.then(-hw + 3.f, jy, 90), 0, 0, 5.8f, Bold, "OUT", P.ink.withA(0.65f), 0.5f, 0.12f);
        }
    }
    void paintAmpPanel(Canvas& cv, const Xf& T, const PedalDef& P) const {
        // brushed aluminium control strip across the top, red piping
        auto D = [&](V2 p) { return sdRoundRect(p - V2{0, -46}, P.w * 0.5f - 10, 38, 4); };
        cv.shape(T, -P.w * 0.5f, -90, P.w * 0.5f, -4, D, [&](V2 p, float d) {
            const float brush = vnoise(p.x * 0.03f, p.y * 4.f, 3) * 0.6f + vnoise(p.x * 0.1f, p.y * 9.f, 4) * 0.4f;
            Col c = Col(0.70f, 0.70f, 0.68f) * (0.85f + 0.2f * brush);
            if (d > -1.5f) c = c * 0.6f;
            const float g = fbm(p.x * 0.05f, p.y * 0.05f, 6, 3);
            return mix(c, Col(0.25f, 0.2f, 0.15f), clamp01((g - 0.6f) * 1.5f));
        });
        cv.shape(T, -P.w * 0.5f, -6, P.w * 0.5f, 2, [&](V2 p) { return sdRoundRect(p - V2{0, -3}, P.w * 0.5f - 10, 2, 1); }, [&](V2, float) { return P.accent; });
        // logo plate
        cv.text(T, 0, 34, 27, Black, "DEADHEAD", P.ink, 0.5f, 0.0f);
                cv.text(T, 92, 14, 9, Bold, "100", P.accent, 0.5f, 0.2f);
        cv.text(T, 0, 50, 7.5f, Bold, P.sub, P.ink.withA(0.75f), 0.5f, 0.22f);
        // corner screws
        for (int sx = -1; sx <= 1; sx += 2) for (int sy = -1; sy <= 1; sy += 2) {
            const V2 c = {sx * (P.w * 0.5f - 11), sy * (P.h * 0.5f - 11)};
            cv.shape(T, c.x - 6, c.y - 6, c.x + 6, c.y + 6, [&](V2 p) { return len(p - c) - 4.2f; }, [&](V2 p, float) {
                const V2 q = p - c; float v = 0.55f + 0.06f * (-q.x - q.y);
                if (std::fabs(q.x * 0.7f + q.y * 0.7f) < 0.8f) v *= 0.35f;  // slot
                return Col(v, v, v * 0.95f);
            });
        }
    }
    void paintNamPanel(Canvas& cv, const Xf& T, const PedalDef& P) const {
        const float hw = P.w * 0.5f, hh = P.h * 0.5f;
        cv.text(T, -hw + 15, -hh + 25, 16, Black, P.name, P.accent, 0.f, 0.02f);
        cv.text(T, -hw + 112, -hh + 25, 6.8f, Bold, P.sub, P.ink.withA(0.85f), 0.f, 0.22f);
        cv.text(T, 135, -hh + 13, 6.5f, Bold, "ON", P.ink.withA(0.8f), 0.5f, 0.2f);
        // LCD bezel (the glass is dynamic)
        auto D = [](V2 p) { return sdRoundRect(p - V2{(kLcdX0 + kLcdX1) * 0.5f, (kLcdY0 + kLcdY1) * 0.5f}, (kLcdX1 - kLcdX0) * 0.5f + 4, (kLcdY1 - kLcdY0) * 0.5f + 4, 3); };
        cv.shape(T, kLcdX0 - 6, kLcdY0 - 6, kLcdX1 + 6, kLcdY1 + 6, D, [](V2 p, float d) {
            const float v = 0.07f + 0.05f * clamp01(-p.y / 20.f + 0.5f) + 0.12f * smooth(-1.2f, 0.f, d);
            return Col(v, v, v * 1.05f);
        });
        // switch legends
        const Col ink = P.ink.withA(0.8f);
        cv.text(T, -20 - 16, 36, 6.3f, Bold, "PRE", ink, 1.f, 0.1f);
        cv.text(T, -20 + 16, 36, 6.3f, Bold, "POST", ink, 0.f, 0.1f);
        cv.text(T, -20, 22, 5.5f, Bold, "AMP", ink.withA(0.55f), 0.5f, 0.25f);
        cv.text(T, 62 - 16, 36, 6.3f, Bold, "FULL", ink, 1.f, 0.1f);
        cv.text(T, 62 + 16, 36, 6.3f, Bold, "LITE", ink, 0.f, 0.1f);
        cv.text(T, 62, 22, 5.5f, Bold, "SIZE", ink.withA(0.55f), 0.5f, 0.25f);
        cv.text(T, -hw + 15, hh - 7, 5.5f, Bold, "LOADS .NAM FILES  -  NOT INCLUDED", ink.withA(0.5f), 0.f, 0.2f);
    }
    void paintMasterPanel(Canvas& cv, const Xf& T, const PedalDef& P) const {
        const Col pink = P.accent, cyan = P.led;
        cv.text(T, -P.w * 0.5f + 14, -P.h * 0.5f + 24, 16, Black, "ZOMBI SS", pink, 0.f, 0.02f);
        cv.text(T, -P.w * 0.5f + 104, -P.h * 0.5f + 24, 8, Bold, "MASTER / DI", cyan, 0.f, 0.25f);
        cv.text(T, P.w * 0.5f - 38, -P.h * 0.5f + 25, 7, Bold, "ACTIVE", P.ink.withA(0.8f), 1.f, 0.15f);
        cv.text(T, 62, 46, 7, Bold, "BYPASS", P.ink.withA(0.8f), 0.5f, 0.2f);
        cv.text(T, 22, -2, 6.5f, Bold, "CLIP", P.ink.withA(0.8f), 0.5f, 0.15f);
        cv.text(T, -P.w * 0.5f + 14, P.h * 0.5f - 10, 6.5f, Bold, "LINE OUT  >  YOUR CAB IR", P.ink.withA(0.55f), 0.f, 0.18f);
        // clip led bezel
        cv.shape(T, 14, 2, 30, 18, [&](V2 p) { return len(p - V2{22, 10}) - 5.f; }, [&](V2 p, float) { const float v = 0.5f + 0.3f * clamp01(-(p.y - 10) / 5.f); return Col(v, v, v); });
    }
    void paintKnobScale(Canvas& cv, const Xf& T, const Ctl& k, Col ink) const {
        const float r0 = k.r + 3.5f, r1 = k.r + 7.f;
        for (int i = 0; i <= 10; ++i) {
            const float a = (-150.f + 30.f * i) * 0.0174533f;
            const V2 d = {std::sin(a), -std::cos(a)};
            const V2 p0 = k.pos + d * r0, p1 = k.pos + d * (i % 5 ? r1 - 1.5f : r1 + 0.5f);
            cv.shape(T, std::min(p0.x, p1.x) - 2, std::min(p0.y, p1.y) - 2, std::max(p0.x, p1.x) + 2, std::max(p0.y, p1.y) + 2,
                     [&](V2 p) { return sdSegment(p, p0, p1, i % 5 ? 0.45f : 0.7f); }, [&](V2, float) { return ink.withA(0.85f); });
        }
        cv.text(T, k.pos.x, k.pos.y + k.r + 17.f, k.r > 12 ? 7.5f : 6.8f, Bold, params()[k.param].label, ink, 0.5f, 0.14f);
    }
    void paintSliderSlot(Canvas& cv, const Xf& T, const Ctl& k, const PedalDef& P) const {
        const V2 c = k.pos;
        cv.shape(T, c.x - 4, c.y - 44, c.x + 4, c.y + 44, [&](V2 p) { return sdRoundRect(p - c, 1.8f, 40, 1.8f); },
                 [&](V2, float d) { return Col(0.04f, 0.04f, 0.04f) * (1.f + 3.f * smooth(-1.f, 0.f, d)); });
        for (int i = 0; i <= 4; ++i) {  // +12 / 0 / -12 ticks
            const float y = c.y - 39 + 19.5f * i;
            cv.shape(T, c.x - 8, y - 1, c.x + 8, y + 1, [&](V2 p) { return sdSegment(p, {c.x - 7.5f, y}, {c.x - 4.f, y}, i == 2 ? 0.6f : 0.4f); }, [&](V2, float) { return P.ink.withA(0.8f); });
        }
        const char* lab = params()[k.param].label;
        cv.text(T, c.x, c.y - 49, 6.6f, Bold, lab, P.ink, 0.5f, 0.0f);
        if (k.param == EqLevel) cv.text(T, c.x - 11, c.y + 3, 5.5f, Bold, "", P.ink, 0.5f);
    }
    void paintStompBase(Canvas& cv, const Xf& T, const Ctl& k) const {
        // hex nut + washer (static); the button itself is dynamic
        const V2 c = k.pos;
        V2 hex[6]; for (int i = 0; i < 6; ++i) { const float a = i * 1.0471976f + 0.26f; hex[i] = c + V2{std::cos(a) * 15.5f, std::sin(a) * 15.5f}; }
        auto D = [&](V2 p) { return sdPolygon(p, hex, 6) - 1.f; };
        dropShadow(cv, T, c.x - 20, c.y - 20, c.x + 20, c.y + 20, D, 2.5f, 3.f, 0.6f);
        cv.shape(T, c.x - 19, c.y - 19, c.x + 19, c.y + 19, D, [&](V2 p, float d) {
            const V2 q = p - c; const float ang = std::atan2(q.y, q.x) - 0.26f;
            const float face = std::floor((ang + 3.14159f) / 1.0471976f);
            const float fa = face * 1.0471976f - 3.14159f + 0.5236f + 0.26f;
            const float l = -(std::cos(fa) * kLight.x + std::sin(fa) * kLight.y);
            float v = 0.52f + 0.28f * l * clamp01((len(q) - 8.f) / 7.f);
            if (d > -1.f) v *= 0.7f;
            return Col(v, v, v * 0.98f);
        });
    }

    // ---------------------------------------------------------- dynamic layer
    void drawDynamic(IRect r) {
        fr.clip = r;
        for (int c = 0; c < int(ctls.size()); ++c) {
            if (intersect(ctlRect(c), r).empty()) continue;
            const Ctl& k = ctls[c];
            const Xf T = xf(k.pedal);
            if (k.kind == Kind::Knob) drawKnob(fr, T, k, values[k.param], pedals[k.pedal].style);
            else if (k.kind == Kind::Slider) drawSliderCap(fr, T, k, values[k.param], pedals[k.pedal]);
            else if (k.kind == Kind::Toggle) drawToggle(fr, T, k, values[k.param] > 0.5f, pedals[k.pedal]);
            else if (k.kind == Kind::Button) drawButton(fr, T, k, c == pressed, pedals[k.pedal]);
            else drawStomp(fr, T, k, c == pressed);
        }
        if (!intersect(lcdRect(), r).empty()) drawLcd(fr);
        for (int p = 0; p < int(pedals.size()); ++p) {
            if (intersect(ledRect(p), r).empty()) continue;
            const bool on = p == master() ? values[Bypass] < 0.5f : values[pedals[p].onParam] > 0.5f && values[Bypass] < 0.5f;
            drawLed(fr, xf(p), ledPos(p), pedals[p].led, on);
            if (p == master()) drawLed(fr, xf(p), {22, 10}, Col(1.f, 0.2f, 0.1f), meter > 0.97f);
        }
        if (bubble >= 0 && !intersect(bubbleRect, r).empty()) drawBubble(fr, bubble);
        fr.resetClip();
    }
    static void drawKnob(Canvas& cv, const Xf& T, const Ctl& k, float v, int style) {
        const Xf K = T.then(k.pos.x, k.pos.y);
        const float R = k.r, ang = (-150.f + 300.f * v) * 0.0174533f;
        const V2 dir = {std::sin(ang), -std::cos(ang)};
        // soft shadow
        dropShadow(cv, K, -R - 4, -R - 4, R + 4, R + 4, [&](V2 p) { return len(p) - R; }, 4.f, 4.5f, 0.75f);
        if (style == Chicken) {
            // round base + pointer-shaped bakelite top
            cv.shape(K, -R, -R, R, R, [&](V2 p) { return len(p) - R * 0.86f; }, [&](V2 p, float d) {
                const float v2 = 0.08f + 0.06f * clamp01(-(p.x * kLight.x + p.y * kLight.y) / R) + 0.1f * smooth(-2, 0, d);
                return Col(v2, v2, v2);
            });
            const V2 tip = dir * (R + 4.f), tail = dir * (-R * 0.55f);
            auto Dp = [&](V2 p) { return sdSegment(p, tail, tip, 0.f) - (4.6f - 2.8f * clamp01(dot(p - tail, dir) / (R * 1.55f + 4))); };
            dropShadow(cv, K, -R - 6, -R - 6, R + 6, R + 6, Dp, 2.f, 2.f, 0.6f);
            cv.shape(K, -R - 6, -R - 6, R + 6, R + 6, Dp, [&](V2 p, float d) {
                const float spec = std::exp(-std::pow(dot(p, {dir.y, -dir.x}) + 1.5f, 2.f) * 0.4f) * 0.35f;
                const float v2 = 0.07f + spec + 0.12f * smooth(-1.6f, 0, d);
                return Col(v2, v2, v2 * 1.05f);
            });
            const V2 a = dir * 1.f, b = dir * (R + 2.f);
            cv.shape(K, -R - 4, -R - 4, R + 4, R + 4, [&](V2 p) { return sdSegment(p, a, b, 0.9f); }, [](V2, float) { return Col(0.95f, 0.94f, 0.9f); });
            return;
        }
        const bool cream = style == Cream, silver = style == Silver;
        cv.shape(K, -R - 1, -R - 1, R + 1, R + 1, [&](V2 p) { return len(p) - R; }, [&](V2 p, float d) {
            const float rr = len(p) / R; const float a = std::atan2(p.y, p.x);
            const float lit = -(p.x * kLight.x + p.y * kLight.y) / R;
            Col base = cream ? Col(0.86f, 0.82f, 0.70f) : silver ? Col(0.72f, 0.72f, 0.7f) : Col(0.07f, 0.07f, 0.075f);
            Col c;
            if (rr > 0.72f) {  // knurled skirt
                const float ridge = 0.5f + 0.5f * std::cos(a * (cream ? 20.f : 34.f));
                c = base * (0.55f + 0.35f * ridge + 0.35f * lit);
                if (d > -1.0f) c = c * 0.6f;
            } else {           // top face with radial highlight
                const float hl = std::exp(-len(p - V2{-R * 0.3f, -R * 0.35f}) / (R * 0.45f));
                c = base * (0.85f + 0.25f * lit); c.r += hl * 0.22f; c.g += hl * 0.22f; c.b += hl * 0.22f;
                if (std::fabs(rr - 0.72f) < 0.05f) c = c * 0.7f;
            }
            return c;
        });
        const V2 a = dir * (R * 0.18f), b = dir * (R * 0.92f);
        const Col line = cream ? Col(0.08f, 0.07f, 0.06f) : silver ? Col(0.05f, 0.05f, 0.05f) : Col(0.97f, 0.96f, 0.92f);
        cv.shape(K, -R, -R, R, R, [&](V2 p) { return sdSegment(p, a, b, R > 12 ? 1.1f : 0.9f); }, [&](V2, float) { return line; });
    }
    static void drawSliderCap(Canvas& cv, const Xf& T, const Ctl& k, float v, const PedalDef& P) {
        const V2 c = {k.pos.x, k.pos.y + (0.5f - v) * 78.f};
        const Xf S = T.then(c.x, c.y);
        auto D = [](V2 p) { return sdRoundRect(p, 6.8f, 4.6f, 1.6f); };
        dropShadow(cv, S, -10, -8, 10, 8, D, 2.5f, 2.f, 0.7f);
        cv.shape(S, -8, -6, 8, 6, D, [&](V2 p, float d) {
            const float v2 = (k.param == EqLevel ? 0.85f : 0.1f) + 0.08f * clamp01(-p.y / 4.f + 0.5f) + 0.15f * smooth(-1.4f, 0, d);
            return Col(v2, v2, v2 * 0.98f);
        });
        cv.shape(S, -7, -1, 7, 1, [](V2 p) { return sdSegment(p, {-5.5f, 0}, {5.5f, 0}, 0.6f); },
                 [&](V2, float) { return k.param == EqLevel ? Col(0.1f, 0.1f, 0.1f) : P.accent; });
    }
    static void drawToggle(Canvas& cv, const Xf& T, const Ctl& k, bool on, const PedalDef& P) {
        const Xf S = T.then(k.pos.x, k.pos.y);
        auto D = [](V2 p) { return sdRoundRect(p, 11.f, 4.5f, 4.5f); };
        cv.shape(S, -13, -7, 13, 7, D, [](V2 p, float d) {
            const float v = 0.03f + 0.04f * clamp01(p.y / 4.f + 0.5f) + 0.25f * smooth(-1.f, 0.f, d);
            return Col(v, v, v);
        });
        const V2 c = {on ? 6.f : -6.f, 0};
        dropShadow(cv, S, c.x - 8, -8, c.x + 8, 8, [&](V2 p) { return len(p - c) - 4.6f; }, 1.5f, 1.5f, 0.6f);
        cv.shape(S, c.x - 6, -6, c.x + 6, 6, [&](V2 p) { return len(p - c) - 4.6f; }, [&](V2 p, float d) {
            const V2 q = p - c; const float spec = std::exp(-len(q - V2{-1.4f, -1.6f}) * 0.8f) * 0.5f;
            float v = 0.6f - 0.06f * q.y + spec;
            if (d > -0.8f) v *= 0.6f;
            return Col(v, v, v * 1.02f);
        });
        (void)P;
    }
    static void drawButton(Canvas& cv, const Xf& T, const Ctl& k, bool down, const PedalDef& P) {
        const Xf S = T.then(k.pos.x, k.pos.y + (down ? 0.6f : 0.f));
        auto D = [](V2 p) { return sdRoundRect(p, 18.f, 7.5f, 3.5f); };
        dropShadow(cv, S, -22, -11, 22, 11, D, down ? 0.8f : 1.8f, 2.f, 0.7f);
        const bool load = k.param == BtnLoad;
        cv.shape(S, -20, -9, 20, 9, D, [&](V2 p, float d) {
            Col c = load ? P.accent * 0.78f : Col(0.2f, 0.19f, 0.2f);
            c = c * ((down ? 0.8f : 1.f) * (1.08f - 0.05f * p.y));
            if (d > -1.2f) c = c * 0.65f;
            return c;
        });
        cv.text(S, 0, 2.6f, 7.2f, Bold, load ? "LOAD" : "EJECT", load ? Col(0.1f, 0.05f, 0.07f) : P.ink, 0.5f, 0.15f);
    }
    void drawLcd(Canvas& cv) const {
        const Xf T = xf(kNamPedal);
        auto D = [](V2 p) { return sdRoundRect(p - V2{(kLcdX0 + kLcdX1) * 0.5f, (kLcdY0 + kLcdY1) * 0.5f}, (kLcdX1 - kLcdX0) * 0.5f, (kLcdY1 - kLcdY0) * 0.5f, 1.5f); };
        const bool on = values[NamOn] > 0.5f && values[Bypass] < 0.5f;
        const Col glass = on ? Col(0.06f, 0.13f, 0.08f) : Col(0.05f, 0.07f, 0.055f);
        cv.shape(T, kLcdX0 - 1, kLcdY0 - 1, kLcdX1 + 1, kLcdY1 + 1, D, [&](V2 p, float) {
            const float scan = 0.94f + 0.06f * (int(p.y * 2.f) & 1);
            return glass * (scan * (1.1f - 0.25f * clamp01((p.y - kLcdY0) / (kLcdY1 - kLcdY0))));
        });
        const Col fg = namError ? Col(1.f, 0.42f, 0.3f) : on ? Col(0.55f, 1.f, 0.62f) : Col(0.3f, 0.52f, 0.33f);
        const float maxW = kLcdX1 - kLcdX0 - 10;
        cv.text(T, kLcdX0 + 5, kLcdY0 + 13, 9.5f, Mono, fit(namLine1, Mono, 9.5f, maxW).c_str(), fg, 0.f);
        cv.text(T, kLcdX0 + 5, kLcdY0 + 26, 7.f, Mono, fit(namLine2, Mono, 7.f, maxW).c_str(), fg.withA(0.75f), 0.f);
    }
    // shorten a string with "..." so it fits in `w` logical pixels
    static std::string fit(std::string s, int font, float size, float w) {
        if (Fonts::width(font, s.c_str(), size) <= w) return s;
        while (!s.empty() && Fonts::width(font, (s + "...").c_str(), size) > w) {
            while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();   // whole UTF-8 chars
            if (!s.empty()) s.pop_back();
        }
        return s + "...";
    }
    static void drawStomp(Canvas& cv, const Xf& T, const Ctl& k, bool down) {
        const Xf S = T.then(k.pos.x, k.pos.y);
        const float R = down ? 9.3f : 10.f;
        dropShadow(cv, S, -14, -14, 14, 14, [&](V2 p) { return len(p) - R; }, down ? 1.f : 2.f, 2.f, 0.7f);
        cv.shape(S, -12, -12, 12, 12, [&](V2 p) { return len(p) - R; }, [&](V2 p, float d) {
            const float rr = len(p) / R;
            const float lit = -(p.x * kLight.x + p.y * kLight.y) / R;
            const float spec = std::exp(-len(p - V2{-3.f, -3.5f}) * 0.45f) * 0.6f;
            float v = (down ? 0.48f : 0.62f) + 0.22f * lit * rr + spec;
            v += 0.04f * std::sin(rr * 40.f);                 // machined rings
            if (d > -1.0f) v *= 0.65f;
            return Col(v, v, v * 1.02f);
        });
    }
    static void drawLed(Canvas& cv, const Xf& T, V2 at, Col col, bool on) {
        const Xf L = T.then(at.x, at.y);
        if (on) cv.shape(L, -26, -26, 26, 26, [](V2 p) { return len(p) - 3.f; }, [&](V2, float d) { return col.withA(0.5f * std::exp(-std::max(0.f, d) / 7.f)); }, 16.f, true);
        cv.shape(L, -5, -5, 5, 5, [](V2 p) { return len(p) - 4.f; }, [&](V2 p, float) {
            const float hot = std::exp(-len(p + V2{0.8f, 1.0f}) * 0.9f);
            Col c = on ? mix(col, Col(1, 1, 0.95f), hot * 0.85f) : col * 0.22f;
            if (!on) { c.r += hot * 0.15f; c.g += hot * 0.15f; c.b += hot * 0.15f; }
            return c;
        });
    }
    void drawBubble(Canvas& cv, int c) {
        const Ctl& k = ctls[c];
        char val[48]; formatValue(k.param, values[k.param], val, sizeof val);
        char txt[96]; std::snprintf(txt, sizeof txt, "%s %s", params()[k.param].label, val);
        const V2 a = bubbleAnchor(c);
        const float w = Fonts::width(Mono, txt, 10.5f) + 16;
        const Xf B = Xf::at(a.x, a.y - 11);
        auto D = [&](V2 p) { return sdRoundRect(p, w * 0.5f, 10, 4); };
        dropShadow(cv, B, -w * 0.5f - 4, -14, w * 0.5f + 4, 14, D, 2, 3, 0.6f);
        cv.shape(B, -w * 0.5f - 1, -11, w * 0.5f + 1, 11, D, [](V2, float d) { return d > -1.2f ? Col(0.85f, 0.18f, 0.45f) : Col(0.06f, 0.06f, 0.07f, 0.94f); });
        cv.text(B, 0, 4, 10.5f, Mono, txt, Col(0.95f, 0.95f, 0.92f), 0.5f);
    }
};

} // namespace zui
