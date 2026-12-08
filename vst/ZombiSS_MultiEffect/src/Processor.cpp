#include "Common.hpp"
#include "dsp/Rig.hpp"
#include <mutex>
#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
#include <xmmintrin.h>
#define ZOMBI_HAS_SSE 1
#endif

namespace zombi {

class Processor final : public IComponent, public IAudioProcessor, public IProcessContextRequirements, public IConnectionPoint {
    zdsp::Rig rig;
    // ---- NAM slot plumbing. Packages are built on the message/UI thread and
    // handed to the audio thread through `incoming`; retired ones come back
    // through `graveyard` and are deleted on the next non-audio call.
    using Package = zdsp::nam::NamPackage;
    Package unloadMarker;                                   // address means "unload"
    std::atomic<Package*> incoming{nullptr}, graveyard{nullptr};
    std::mutex namMutex;                                    // guards the strings below (never taken on the audio thread)
    std::string namPath, namName, namDetail; bool namOk = false;
    std::atomic<int> namLatency{0};
    IHostApplication* host = nullptr;
    IConnectionPoint* peer = nullptr;
    SpeakerArrangement in = SpeakerArr::kStereo, out = SpeakerArr::kStereo;
    bool inputActive = true, outputActive = true;
    double rate = 48000.;
    std::array<std::atomic<float>, StateCount> published{};
    std::mutex stateMutex; State restored{}; std::atomic<bool> pending{false};
    float meterHold = 0; int meterCountdown = 0;
    std::vector<float> mono, wet;

    void consumeRestore() {
        if (!pending.load(std::memory_order_acquire)) return;
        std::unique_lock<std::mutex> lock(stateMutex, std::try_to_lock);
        if (!lock.owns_lock()) return;
        for (int i = 0; i < StateCount; ++i) { rig.values[i] = restored[i]; published[i].store(restored[i], std::memory_order_relaxed); }
        rig.applyParams();
        pending.store(false, std::memory_order_release);
    }
public:
    Processor() {
        rig.setDefaults();
        for (int i = 0; i < StateCount; ++i) published[i] = rig.values[i];
    }
    ZOMBI_REFS
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (same(iid, IAudioProcessor_iid)) return provide(obj, static_cast<IAudioProcessor*>(this));
        if (same(iid, IProcessContextRequirements_iid)) return provide(obj, static_cast<IProcessContextRequirements*>(this));
        if (same(iid, IConnectionPoint_iid)) return provide(obj, static_cast<IConnectionPoint*>(this));
        if (same(iid, IComponent_iid) || same(iid, FUnknown_iid) || same(iid, IPluginBase_iid)) return provide(obj, static_cast<IComponent*>(this));
        return provide(obj, nullptr);
    }
    ~Processor() {
        collectGarbage();
        if (auto* p = incoming.exchange(nullptr)) if (p != &unloadMarker) delete p;
        delete rig.setNamNow(nullptr);
        if (host) host->release();
    }
    tresult PLUGIN_API initialize(FUnknown* ctx) override {
        if (ctx && !host) ctx->queryInterface(IHostApplication_iid, (void**)&host);
        return kResultOk;
    }
    tresult PLUGIN_API terminate() override { if (host) { host->release(); host = nullptr; } peer = nullptr; return kResultOk; }

    // ---- IConnectionPoint
    tresult PLUGIN_API connect(IConnectionPoint* other) override { if (!other) return kInvalidArgument; peer = other; return kResultOk; }
    tresult PLUGIN_API disconnect(IConnectionPoint* other) override { if (peer == other) peer = nullptr; return kResultOk; }
    tresult PLUGIN_API notify(IMessage* msg) override {
        if (!msg || !msg->getMessageID()) return kInvalidArgument;
        if (!std::strcmp(msg->getMessageID(), kMsgNamLoad)) { loadNam(getText(msg->getAttributes(), "path"), false); sendInfo(); return kResultOk; }
        if (!std::strcmp(msg->getMessageID(), kMsgNamQuery)) { sendInfo(); return kResultOk; }
        return kResultFalse;
    }
    void sendInfo() {
        collectGarbage();
        if (!peer) return;
        IMessage* m = newMessage(host, kMsgNamInfo); if (!m) return;
        { std::lock_guard<std::mutex> lock(namMutex);
          auto* a = m->getAttributes();
          setText(a, "path", namPath); setText(a, "name", namName); setText(a, "detail", namDetail);
          if (a) { a->setInt("ok", namOk ? 1 : 0); a->setInt("latency", int64(getLatencySamples())); } }
        peer->notify(m); m->release();
    }
    void collectGarbage() { delete graveyard.exchange(nullptr); }
    // Load (or with an empty path, unload) a .nam file. Non-audio thread.
    // On failure the current model keeps playing. From a preset (fromState) the
    // path is remembered so a preset whose model is missing on this machine keeps
    // its reference; from the editor the previous model and path stay in place.
    void loadNam(const std::string& path, bool fromState = true) {
        collectGarbage();
        Package* pkg = nullptr; std::string err;
        if (path.empty()) pkg = &unloadMarker;
        else {
            auto p = std::make_unique<Package>();
            if (p->load(path, rate)) pkg = p.release(); else err = p->model.error;
        }
        std::lock_guard<std::mutex> lock(namMutex);
        if (!pkg && !fromState) { namDetail = "LOAD FAILED: " + err; return; }
        namPath = path;
        if (!pkg) { namOk = false; namName = "load failed"; namDetail = err; return; }
        if (pkg == &unloadMarker) { namOk = false; namName.clear(); namDetail.clear(); namLatency = 0; }
        else {
            const auto& i = pkg->model.info;
            namOk = true; namName = i.name;
            namDetail = i.gear;
            if (pkg->model.subs.size() > 1) namDetail += namDetail.empty() ? "Lite/Full" : " - Lite/Full";
            if (i.sampleRate != int(std::lround(rate))) namDetail += " - resampled " + std::to_string(i.sampleRate / 1000) + "k";
            namLatency = pkg->runner.latency();
        }
        if (auto* old = incoming.exchange(pkg)) if (old != &unloadMarker) delete old;
    }
    // Not processing (setupProcessing / setActive): apply any queued package now.
    void applyIncomingNow() {
        if (auto* p = incoming.exchange(nullptr)) delete rig.setNamNow(p == &unloadMarker ? nullptr : p);
        collectGarbage();
        if (auto* r = rig.takeRetired()) delete r;
    }
    tresult PLUGIN_API getControllerClassId(TUID dst) override { std::memcpy(dst, controllerID, 16); return kResultOk; }
    tresult PLUGIN_API setIoMode(IoMode) override { return kResultOk; }
    int32 PLUGIN_API getBusCount(MediaType type, BusDirection dir) override { return type == kAudio && (dir == kInput || dir == kOutput); }
    tresult PLUGIN_API getBusInfo(MediaType type, BusDirection dir, int32 index, BusInfo& info) override {
        if (!getBusCount(type, dir) || index != 0) return kInvalidArgument;
        info = {}; info.mediaType = kAudio; info.direction = dir; info.busType = kMain; info.flags = BusInfo::kDefaultActive;
        info.channelCount = (dir == kInput ? in : out) == SpeakerArr::kMono ? 1 : 2;
        label(info.name, dir == kInput ? "Guitar DI" : "Line out (to cab IR)"); return kResultOk;
    }
    tresult PLUGIN_API getRoutingInfo(RoutingInfo&, RoutingInfo&) override { return kNotImplemented; }
    tresult PLUGIN_API activateBus(MediaType type, BusDirection dir, int32 index, TBool on) override {
        if (!getBusCount(type, dir) || index != 0) return kInvalidArgument;
        (dir == kInput ? inputActive : outputActive) = on != 0; return kResultOk;
    }
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* i, int32 ni, SpeakerArrangement* o, int32 no) override {
        auto valid = [](SpeakerArrangement a) { return a == SpeakerArr::kMono || a == SpeakerArr::kStereo; };
        if (ni != 1 || no != 1 || !i || !o || !valid(*i) || !valid(*o)) return kResultFalse;
        in = *i; out = *o; return kResultOk;
    }
    tresult PLUGIN_API getBusArrangement(BusDirection dir, int32 index, SpeakerArrangement& arr) override {
        if (index != 0 || !getBusCount(kAudio, dir)) return kInvalidArgument;
        arr = dir == kInput ? in : out; return kResultOk;
    }
    tresult PLUGIN_API setActive(TBool on) override {
        if (on) { consumeRestore(); applyIncomingNow(); rig.prepare(rate); refreshLatency(); }
        return kResultOk;
    }
    tresult PLUGIN_API setState(IBStream* s) override {
        State tmp{}; std::string path;
        if (!readState(s, tmp, &path)) return kResultFalse;
        { std::lock_guard<std::mutex> lock(stateMutex); restored = tmp; pending.store(true, std::memory_order_release); }
        std::string current; { std::lock_guard<std::mutex> lock(namMutex); current = namPath; }
        if (path != current) { loadNam(path); sendInfo(); }
        return kResultOk;
    }
    tresult PLUGIN_API getState(IBStream* s) override {
        State tmp{};
        { std::lock_guard<std::mutex> lock(stateMutex);
          if (pending.load()) tmp = restored; else for (int i = 0; i < StateCount; ++i) tmp[i] = published[i].load(); }
        std::string path; { std::lock_guard<std::mutex> lock(namMutex); path = namPath; }
        return writeState(s, tmp, path);
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size) override { return size == kSample32 || size == kSample64 ? kResultOk : kResultFalse; }
    uint32 PLUGIN_API getLatencySamples() override { return uint32(rig.osLatency() + namLatency.load()); }
    void refreshLatency() { auto* p = rig.namPackage(); namLatency = p ? p->runner.latency() : 0; }
    uint32 PLUGIN_API getProcessContextRequirements() override { return 0; }
    tresult PLUGIN_API setupProcessing(ProcessSetup& s) override {
        if (!std::isfinite(s.sampleRate) || s.sampleRate < 22050 || s.sampleRate > 384000 || canProcessSampleSize(s.symbolicSampleSize) != kResultOk) return kResultFalse;
        rate = s.sampleRate;
        mono.assign(zdsp::Rig::kMaxBlock, 0.f); wet.assign(zdsp::Rig::kMaxBlock, 0.f);
        applyIncomingNow();
        rig.prepare(rate);
        refreshLatency();
        return kResultOk;
    }
    tresult PLUGIN_API setProcessing(TBool) override { return kResultOk; }
    uint32 PLUGIN_API getTailSamples() override {
        double seconds = 0.3;
        if (published[DlOn].load() > 0.5f) {
            const double t = params()[DlTime].toPlain(published[DlTime].load()) * 0.001;
            const double fb = 0.92 * published[DlFeedback].load();
            const int repeats = fb > 0.001 ? 1 + int(std::ceil(std::log(1e-4) / std::log(fb))) : 1;
            seconds += t * std::min(repeats, 200);
        }
        return uint32(std::ceil(rate * seconds));
    }

    template <class T> void render(ProcessData& d, int from, int to) {
        auto get = [](AudioBusBuffers& bus, int c) -> T* {
            if (c >= bus.numChannels) return nullptr;
            if constexpr (sizeof(T) == 4) return bus.channelBuffers32 ? bus.channelBuffers32[c] : nullptr;
            else return bus.channelBuffers64 ? bus.channelBuffers64[c] : nullptr;
        };
        T *left = nullptr, *a = nullptr, *b = nullptr;
        if (inputActive && d.numInputs && d.inputs && d.inputs[0].numChannels > 0) left = get(d.inputs[0], 0);
        if (outputActive && d.numOutputs && d.outputs) { a = get(d.outputs[0], 0); b = get(d.outputs[0], 1); }
        for (int n = from; n < to;) {
            const int len = std::min(zdsp::Rig::kMaxBlock, to - n);
            for (int i = 0; i < len; ++i) mono[i] = left ? float(left[n + i]) : 0.f;
            rig.process(mono.data(), wet.data(), len);
            // in-place hosts: input and output may alias, so write after reading the block
            for (int i = 0; i < len; ++i) { if (a) a[n + i] = T(wet[i]); if (b) b[n + i] = T(wet[i]); }
            n += len;
        }
    }

    tresult PLUGIN_API process(ProcessData& d) override {
#ifdef ZOMBI_HAS_SSE
        const unsigned csr = _mm_getcsr(); _mm_setcsr(csr | 0x8040);  // flush denormals to zero
#endif
        consumeRestore();
        if (!rig.namBusy() && incoming.load(std::memory_order_relaxed)) {
            if (auto* p = incoming.exchange(nullptr)) rig.offerNam(p == &unloadMarker ? nullptr : p);
        }
        if (d.numSamples < 0 || canProcessSampleSize(d.symbolicSampleSize) != kResultOk) return kInvalidArgument;
        struct Cursor { IParamValueQueue* q = nullptr; int index = 0, total = 0, offset = 0; double value = 0;
            void advance() { while (index < total) if (q->getPoint(index++, offset, value) == kResultOk && std::isfinite(value)) return; q = nullptr; } };
        std::array<Cursor, StateCount> cursors{}; std::array<int, StateCount> ids{}; int used = 0;
        if (auto* changes = d.inputParameterChanges) {
            for (int j = 0; j < changes->getParameterCount(); ++j) {
                auto* q = changes->getParameterData(j); if (!q) continue;
                const auto id = q->getParameterId(); if (id >= uint32(StateCount) || cursors[id].q) continue;
                auto& c = cursors[id]; c.q = q; c.total = q->getPointCount(); c.advance();
                if (c.q) ids[used++] = int(id);
            }
        }
        if (d.numOutputs && d.outputs) d.outputs[0].silenceFlags = 0;
        rig.inPeak = 0;
        int start = 0;
        do {
            int end = d.numSamples; bool changed = false;
            for (int j = 0; j < used; ++j) {
                auto& c = cursors[ids[j]];
                while (c.q && c.offset <= start) {
                    const float v = float(std::clamp(c.value, 0.0, 1.0));
                    rig.values[ids[j]] = v; published[ids[j]].store(v, std::memory_order_relaxed); changed = true; c.advance();
                }
                if (c.q) end = std::min(end, c.offset);
            }
            if (changed) rig.applyParams();
            if (d.numSamples > 0) {
                if (d.symbolicSampleSize == kSample32) render<float>(d, start, end); else render<double>(d, start, end);
            }
            start = end;
        } while (start < d.numSamples);
        if (!graveyard.load(std::memory_order_relaxed)) if (auto* r = rig.takeRetired()) graveyard.store(r);
        // input peak meter for the editor's clip LED (held ~0.4 s)
        if (rig.inPeak >= meterHold) { meterHold = std::min(1.f, rig.inPeak); meterCountdown = int(0.4 * rate); }
        else if ((meterCountdown -= std::max(0, d.numSamples)) <= 0) meterHold = std::min(1.f, rig.inPeak);
        if (auto* outChanges = d.outputParameterChanges) {
            int32 idx = 0;
            if (auto* q = outChanges->addParameterData(InputPeak, idx)) { int32 p = 0; q->addPoint(0, meterHold, p); }
        }
#ifdef ZOMBI_HAS_SSE
        _mm_setcsr(csr);
#endif
        return kResultOk;
    }
};
IComponent* newProcessor() { return new Processor; }
} // namespace zombi
