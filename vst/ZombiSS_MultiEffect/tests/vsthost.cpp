// Minimal VST3 ABI test host for ZOMBI SS 2.x.
// Loads the built module only through its exported GetPluginFactory, the way a
// DAW does, and checks: factory/classes, bus setup, 32/64-bit processing at odd
// block sizes, sample-accurate parameter queues, bypass, latency report, state
// round trip (processor -> controller), parameter metadata, and on Windows the
// editor opening in a real window.
//   vsthost <path to module binary>
#include "Common.hpp"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
using zombi::same;

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++failures; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

#define HOST_REFS \
    uint32 PLUGIN_API addRef() override { return 1; } \
    uint32 PLUGIN_API release() override { return 1; }

struct Stream final : IBStream {
    std::vector<char> data; size_t pos = 0;
    HOST_REFS
    tresult PLUGIN_API queryInterface(const TUID iid, void** o) override {
        if (same(iid, IBStream_iid) || same(iid, FUnknown_iid)) { *o = this; return kResultOk; } *o = nullptr; return kNoInterface;
    }
    tresult PLUGIN_API read(void* b, int32 n, int32* got) override {
        const size_t k = std::min(size_t(std::max(0, n)), data.size() - pos);
        std::memcpy(b, data.data() + pos, k); pos += k; if (got) *got = int32(k); return kResultOk;
    }
    tresult PLUGIN_API write(void* b, int32 n, int32* wrote) override {
        if (pos + n > data.size()) data.resize(pos + n);
        std::memcpy(data.data() + pos, b, n); pos += n; if (wrote) *wrote = n; return kResultOk;
    }
    tresult PLUGIN_API seek(int64 p, int32 mode, int64* r) override {
        int64 base = mode == kIBSeekSet ? 0 : mode == kIBSeekCur ? int64(pos) : int64(data.size());
        pos = size_t(std::clamp<int64>(base + p, 0, int64(data.size()))); if (r) *r = int64(pos); return kResultOk;
    }
    tresult PLUGIN_API tell(int64* p) override { if (p) *p = int64(pos); return kResultOk; }
};

struct Queue final : IParamValueQueue {
    ParamID id; std::vector<std::pair<int32, ParamValue>> pts;
    explicit Queue(ParamID i) : id(i) {}
    HOST_REFS
    tresult PLUGIN_API queryInterface(const TUID, void** o) override { *o = nullptr; return kNoInterface; }
    ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override { return int32(pts.size()); }
    tresult PLUGIN_API getPoint(int32 i, int32& off, ParamValue& v) override {
        if (i < 0 || i >= int32(pts.size())) return kInvalidArgument;
        off = pts[i].first; v = pts[i].second; return kResultOk;
    }
    tresult PLUGIN_API addPoint(int32 off, ParamValue v, int32& idx) override { pts.push_back({off, v}); idx = int32(pts.size()) - 1; return kResultOk; }
};
struct Changes final : IParameterChanges {
    std::vector<Queue> qs;
    HOST_REFS
    tresult PLUGIN_API queryInterface(const TUID, void** o) override { *o = nullptr; return kNoInterface; }
    int32 PLUGIN_API getParameterCount() override { return int32(qs.size()); }
    IParamValueQueue* PLUGIN_API getParameterData(int32 i) override { return i >= 0 && i < int32(qs.size()) ? &qs[i] : nullptr; }
    IParamValueQueue* PLUGIN_API addParameterData(const ParamID& id, int32& idx) override {
        for (size_t i = 0; i < qs.size(); ++i) if (qs[i].id == id) { idx = int32(i); return &qs[i]; }
        qs.reserve(64); qs.emplace_back(id); idx = int32(qs.size()) - 1; return &qs.back();
    }
};

template <class T> struct Rig {
    IAudioProcessor* ap; int inCh, outCh; std::vector<std::vector<T>> in, out; std::vector<T*> ip, op;
    Rig(IAudioProcessor* p, int ic, int oc) : ap(p), inCh(ic), outCh(oc), in(ic), out(oc), ip(ic), op(oc) {}
    // runs `x` through the plugin in blocks of `block`; returns left output
    std::vector<T> run(const std::vector<float>& x, int block, Changes* first = nullptr, Changes* outs = nullptr) {
        std::vector<T> y(x.size());
        for (size_t n = 0; n < x.size(); n += block) {
            const int len = int(std::min<size_t>(block, x.size() - n));
            for (int c = 0; c < inCh; ++c) { in[c].assign(len, 0); for (int i = 0; i < len; ++i) in[c][i] = T(x[n + i]); ip[c] = in[c].data(); }
            for (int c = 0; c < outCh; ++c) { out[c].assign(len, T(123)); op[c] = out[c].data(); }
            AudioBusBuffers ib{}, ob{};
            ib.numChannels = inCh; ob.numChannels = outCh;
            if constexpr (sizeof(T) == 4) { ib.channelBuffers32 = (Sample32**)ip.data(); ob.channelBuffers32 = (Sample32**)op.data(); }
            else { ib.channelBuffers64 = (Sample64**)ip.data(); ob.channelBuffers64 = (Sample64**)op.data(); }
            ProcessData d{};
            d.processMode = kRealtime; d.symbolicSampleSize = sizeof(T) == 4 ? kSample32 : kSample64; d.numSamples = len;
            d.numInputs = 1; d.numOutputs = 1; d.inputs = &ib; d.outputs = &ob;
            Changes none; Changes sink;
            d.inputParameterChanges = (n == 0 && first) ? first : &none;
            d.outputParameterChanges = outs ? outs : &sink;
            CHECK(ap->process(d) == kResultOk, "process() failed");
            for (int i = 0; i < len; ++i) {
                y[n + i] = out[0][i];
                if (outCh > 1 && out[1][i] != out[0][i]) { CHECK(false, "right channel differs from left at %zu", n + i); outCh = 1; }
            }
        }
        return y;
    }
};

template <class T> static bool finite(const std::vector<T>& v) { for (T s : v) if (!std::isfinite(double(s)) || std::fabs(double(s)) > 8) return false; return true; }
template <class T> static double rms(const std::vector<T>& v, size_t from = 0) {
    double s = 0; for (size_t i = from; i < v.size(); ++i) s += double(v[i]) * double(v[i]); return std::sqrt(s / std::max<size_t>(1, v.size() - from));
}
static std::vector<float> sine(double rate, double f, double amp, int n) {
    std::vector<float> v(n); for (int i = 0; i < n; ++i) v[i] = float(amp * std::sin(6.283185307179586 * f * i / rate)); return v;
}
static std::string ascii(const String128 s) { std::string r; for (int i = 0; s[i] && i < 128; ++i) r += char(s[i] < 128 ? s[i] : '?'); return r; }

static bool setup(IComponent* comp, IAudioProcessor* ap, double rate, int sampleSize, SpeakerArrangement inArr) {
    SpeakerArrangement i = inArr, o = SpeakerArr::kStereo;
    if (ap->setBusArrangements(&i, 1, &o, 1) != kResultOk) return false;
    ProcessSetup ps{kRealtime, sampleSize, 4096, rate};
    if (ap->setupProcessing(ps) != kResultOk) return false;
    comp->activateBus(kAudio, kInput, 0, true); comp->activateBus(kAudio, kOutput, 0, true);
    return comp->setActive(true) == kResultOk && ap->setProcessing(true) == kResultOk;
}
static void teardown(IComponent* comp, IAudioProcessor* ap) { ap->setProcessing(false); comp->setActive(false); }

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: vsthost <module>\n"); return 2; }
#ifdef _WIN32
    HMODULE lib = LoadLibraryA(argv[1]);
    if (!lib) { std::printf("LoadLibrary failed (%lu)\n", GetLastError()); return 1; }
    auto sym = [&](const char* n) { return (void*)GetProcAddress(lib, n); };
    auto init = (bool (*)())sym("InitDll"); auto exitm = (bool (*)())sym("ExitDll");
    CHECK(init && init(), "InitDll");
#else
    void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!lib) { std::printf("dlopen failed: %s\n", dlerror()); return 1; }
    auto sym = [&](const char* n) { return dlsym(lib, n); };
    auto init = (bool (*)(void*))sym("ModuleEntry"); auto exitm = (bool (*)())sym("ModuleExit");
    CHECK(init && init(lib), "ModuleEntry");
#endif
    auto getFactory = (IPluginFactory * (PLUGIN_API*)())sym("GetPluginFactory");
    if (!getFactory) { std::printf("no GetPluginFactory export\n"); return 1; }
    IPluginFactory* f = getFactory();
    PFactoryInfo fi{}; f->getFactoryInfo(&fi);
    std::printf("factory: %s, %d classes\n", fi.vendor, f->countClasses());
    CHECK(f->countClasses() == 2, "class count");
    TUID procCid{}, ctrlCid{};
    for (int i = 0; i < f->countClasses(); ++i) {
        PClassInfo ci{}; f->getClassInfo(i, &ci);
        std::printf("  class %d: %-24s %s\n", i, ci.name, ci.category);
        if (!std::strcmp(ci.category, kVstAudioEffectClass)) std::memcpy(procCid, ci.cid, 16);
        if (!std::strcmp(ci.category, kVstComponentControllerClass)) std::memcpy(ctrlCid, ci.cid, 16);
    }
    IPluginFactory2* f2 = nullptr;
    if (f->queryInterface(IPluginFactory2_iid, (void**)&f2) == kResultOk) {
        PClassInfo2 c2{}; f2->getClassInfo2(0, &c2);
        std::printf("  subcategories '%s', version %s, sdk %s\n", c2.subCategories, c2.version, c2.sdkVersion);
        f2->release();
    }

    IComponent* comp = nullptr;
    CHECK(f->createInstance(procCid, IComponent_iid, (void**)&comp) == kResultOk && comp, "create processor");
    if (!comp) return 1;
    comp->initialize(nullptr);
    IAudioProcessor* ap = nullptr;
    CHECK(comp->queryInterface(IAudioProcessor_iid, (void**)&ap) == kResultOk && ap, "IAudioProcessor");
    TUID ctrlFromComp{}; comp->getControllerClassId(ctrlFromComp);
    CHECK(same((const char*)ctrlFromComp, (const char*)ctrlCid), "controller class id mismatch");
    CHECK(ap->canProcessSampleSize(kSample64) == kResultOk, "64-bit support");
    {
        SpeakerArrangement bad = SpeakerArr::k51, o = SpeakerArr::kStereo;
        CHECK(ap->setBusArrangements(&bad, 1, &o, 1) != kResultOk, "accepted 5.1 input");
        ProcessSetup ps{kRealtime, kSample32, 512, 1e6};
        CHECK(ap->setupProcessing(ps) != kResultOk, "accepted 1 MHz rate");
    }

    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        CHECK(setup(comp, ap, rate, kSample32, SpeakerArr::kMono), "setup %.0f", rate);
        const uint32 lat = ap->getLatencySamples();
        Rig<float> r(ap, 1, 2);
        auto x = sine(rate, 110, 0.25, int(rate * 0.5));
        auto y = r.run(x, 512);
        const double level = 20 * std::log10(rms(y, y.size() / 2) + 1e-12);
        std::printf("%6.0f Hz: latency %u smp (%.3f ms), default-patch output %.1f dBFS rms, tail %u smp\n",
                    rate, lat, 1000.0 * lat / rate, level, ap->getTailSamples());
        CHECK(finite(y), "non-finite/huge output at %.0f", rate);
        CHECK(level > -30 && level < -3, "output level %.1f dB out of range", level);
        CHECK(lat <= 16, "latency %u", lat);
        teardown(comp, ap);
    }

    // odd block sizes and 64-bit, stereo input: must equal the 512-block float run
    {
        setup(comp, ap, 48000, kSample32, SpeakerArr::kStereo);
        Rig<float> r(ap, 2, 2); auto x = sine(48000, 196, 0.2, 24000);
        auto ref = r.run(x, 512); teardown(comp, ap);
        for (int block : {1, 7, 33, 4096}) {
            setup(comp, ap, 48000, kSample32, SpeakerArr::kStereo);
            Rig<float> r2(ap, 2, 2); auto y = r2.run(x, block); teardown(comp, ap);
            double err = 0; for (size_t i = 0; i < y.size(); ++i) err = std::max(err, double(std::fabs(y[i] - ref[i])));
            CHECK(err < 2e-3, "block %d deviates %.2e from block 512", block, err);
            std::printf("block %4d: max deviation from 512-block run %.2e\n", block, err);
        }
        setup(comp, ap, 48000, kSample64, SpeakerArr::kStereo);
        Rig<double> r3(ap, 2, 2); auto y = r3.run(x, 256); teardown(comp, ap);
        double err = 0; for (size_t i = 0; i < y.size(); ++i) err = std::max(err, std::fabs(y[i] - double(ref[i])));
        CHECK(finite(y) && err < 2e-3, "64-bit deviates %.2e", err);
        std::printf("64-bit    : max deviation %.2e\n", err);
    }

    // zero-length process (hosts use this to flush parameters)
    {
        setup(comp, ap, 48000, kSample32, SpeakerArr::kMono);
        Changes ch; int32 idx; ch.addParameterData(zombi::AmpGain, idx)->addPoint(0, 0.2, idx);
        ProcessData d{}; d.symbolicSampleSize = kSample32; d.numSamples = 0; d.inputParameterChanges = &ch;
        CHECK(ap->process(d) == kResultOk, "zero-sample process with no buses");
        teardown(comp, ap);
    }

    // bypass via automation: output must be the dry input (latency-compensated)
    {
        setup(comp, ap, 48000, kSample32, SpeakerArr::kMono);
        const uint32 lat = ap->getLatencySamples();
        Changes ch; int32 idx; ch.addParameterData(zombi::Bypass, idx)->addPoint(0, 1.0, idx);
        Rig<float> r(ap, 1, 2); auto x = sine(48000, 330, 0.3, 48000);
        auto y = r.run(x, 256, &ch);
        double err = 0; for (size_t i = 24000; i < y.size(); ++i) err = std::max(err, double(std::fabs(y[i] - x[i - lat])));
        std::printf("bypass    : max |out - in(delayed %u)| = %.2e\n", lat, err);
        CHECK(err < 1e-5, "bypass not transparent (%.2e)", err);
        Changes off; off.addParameterData(zombi::Bypass, idx)->addPoint(0, 0.0, idx);
        r.run(sine(48000, 330, 0.3, 4800), 256, &off);
        teardown(comp, ap);
    }

    // sample-accurate automation inside a block, plus the input-peak meter output
    {
        setup(comp, ap, 48000, kSample32, SpeakerArr::kMono);
        Changes ch; int32 idx;
        ch.addParameterData(zombi::OutputLevel, idx)->addPoint(100, 0.0, idx);  // mute (-30 dB) at sample 100
        Changes outs;
        Rig<float> r(ap, 1, 2); auto x = sine(48000, 220, 0.5, 4096);
        auto y = r.run(x, 4096, &ch, &outs);
        double before = 0, after = 0;
        for (int i = 0; i < 100; ++i) before = std::max(before, double(std::fabs(y[i])));
        for (int i = 3000; i < 4096; ++i) after = std::max(after, double(std::fabs(y[i])));
        bool meter = false;
        for (auto& q : outs.qs) if (q.id == zombi::InputPeak && !q.pts.empty()) { meter = true; std::printf("meter     : input peak %.3f\n", q.pts.back().second); CHECK(std::fabs(q.pts.back().second - 0.5) < 0.05, "meter value"); }
        CHECK(meter, "no InputPeak output parameter");
        std::printf("automation: peak before %.3f, after output->min %.4f\n", before, after);
        CHECK(after < before * 0.06, "output level automation not applied");
        teardown(comp, ap);
    }

    // denormal / silence: after a burst, the tail must reach true silence (gate) and stay finite
    {
        setup(comp, ap, 48000, kSample32, SpeakerArr::kMono);
        Rig<float> r(ap, 1, 2); auto x = sine(48000, 82.4, 0.5, 48000 * 3);
        for (size_t i = 24000; i < x.size(); ++i) x[i] = 0;
        auto y = r.run(x, 128);
        double tail = 0; for (size_t i = y.size() - 4800; i < y.size(); ++i) tail = std::max(tail, double(std::fabs(y[i])));
        std::printf("silence   : last 100 ms peak %.2e (%.0f dBFS)\n", tail, 20 * std::log10(tail + 1e-30));
        CHECK(finite(y) && tail < 1e-5, "tail not silent");
        teardown(comp, ap);
    }

    // state: processor -> stream -> controller, and processor round trip
    IEditController* ec = nullptr;
    CHECK(f->createInstance(ctrlCid, IEditController_iid, (void**)&ec) == kResultOk && ec, "create controller");
    ec->initialize(nullptr);
    {
        CHECK(ec->getParameterCount() == zombi::ParamCount, "param count %d", ec->getParameterCount());
        int automatable = 0, bypassFlag = 0;
        for (int i = 0; i < ec->getParameterCount(); ++i) {
            ParameterInfo pi{}; ec->getParameterInfo(i, pi);
            CHECK(pi.id == ParamID(i), "param id");
            if (pi.flags & ParameterInfo::kCanAutomate) ++automatable;
            if (pi.flags & ParameterInfo::kIsBypass) ++bypassFlag;
            String128 s{}; ec->getParamStringByValue(pi.id, pi.defaultNormalizedValue, s);
            ParamValue back = -1;
            if (ec->getParamValueByString(pi.id, s, back) == kResultOk && pi.stepCount == 0)
                CHECK(std::fabs(back - pi.defaultNormalizedValue) < 0.02, "string round trip %s '%s' %.3f->%.3f", ascii(pi.title).c_str(), ascii(s).c_str(), pi.defaultNormalizedValue, back);
        }
        std::printf("params    : %d total, %d automatable, %d bypass\n", ec->getParameterCount(), automatable, bypassFlag);
        CHECK(bypassFlag == 1, "bypass flag count");

        setup(comp, ap, 48000, kSample32, SpeakerArr::kMono);
        Changes ch; int32 idx; ch.addParameterData(zombi::AmpGain, idx)->addPoint(0, 0.123, idx);
        ch.addParameterData(zombi::DlOn, idx)->addPoint(0, 1.0, idx);
        Rig<float> r(ap, 1, 2); r.run(sine(48000, 100, 0.1, 512), 512, &ch);
        Stream s; CHECK(comp->getState(&s) == kResultOk, "getState");
        std::printf("state     : %zu bytes\n", s.data.size());
        s.seek(0, IBStream::kIBSeekSet, nullptr);
        CHECK(ec->setComponentState(&s) == kResultOk, "controller setComponentState");
        CHECK(std::fabs(ec->getParamNormalized(zombi::AmpGain) - 0.123) < 1e-6 && ec->getParamNormalized(zombi::DlOn) > 0.5, "controller did not receive state");
        teardown(comp, ap);

        IComponent* comp2 = nullptr; f->createInstance(procCid, IComponent_iid, (void**)&comp2);
        s.seek(0, IBStream::kIBSeekSet, nullptr);
        CHECK(comp2->setState(&s) == kResultOk, "setState");
        Stream s2; comp2->getState(&s2);
        CHECK(s2.data == s.data, "state round trip not identical");
        Stream junk; uint32_t garbage[3] = {0xdeadbeef, 1, 3}; junk.write(garbage, sizeof garbage, nullptr); junk.seek(0, IBStream::kIBSeekSet, nullptr);
        CHECK(comp2->setState(&junk) != kResultOk, "accepted garbage state");
        comp2->terminate(); comp2->release();
    }

#ifdef _WIN32
    // editor: open in a real top-level window, pump messages, resize scale, close
    {
        IPlugView* view = ec->createView(ViewType::kEditor);
        CHECK(view, "createView returned null");
        if (view) {
            CHECK(view->isPlatformTypeSupported(kPlatformTypeHWND) == kResultTrue, "HWND unsupported");
            ViewRect vr{}; view->getSize(&vr);
            std::printf("editor    : %d x %d\n", vr.getWidth(), vr.getHeight());
            HWND parent = CreateWindowExA(0, "STATIC", "host", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, vr.getWidth() + 16, vr.getHeight() + 40, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
            CHECK(view->attached(parent, kPlatformTypeHWND) == kResultOk, "attached");
            const DWORD t0 = GetTickCount();
            MSG m;
            while (GetTickCount() - t0 < 1500) { while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } Sleep(10); }
            IPlugViewContentScaleSupport* sc = nullptr;
            if (view->queryInterface(IPlugViewContentScaleSupport_iid, (void**)&sc) == kResultOk && sc) {
                CHECK(sc->setContentScaleFactor(1.5f) == kResultOk, "scale 1.5");
                view->getSize(&vr); std::printf("editor    : at 1.5x %d x %d\n", vr.getWidth(), vr.getHeight());
                const DWORD t1 = GetTickCount();
                while (GetTickCount() - t1 < 1500) { while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } Sleep(10); }
                sc->release();
            }
            CHECK(view->removed() == kResultOk, "removed");
            view->release();
            DestroyWindow(parent);
        }
    }
#endif

    ec->terminate(); ec->release();
    ap->release(); comp->terminate(); comp->release();
    f->release();
    if (exitm) exitm();
    std::printf(failures ? "\n%d FAILURE(S)\n" : "\nALL HOST CHECKS PASSED\n", failures);
    return failures ? 1 : 0;
}
