#pragma once
#include "Common.hpp"
#include "dsp/Nam.hpp"
#include <mutex>
namespace zombi {
class Controller final : public IEditController, public IConnectionPoint {
public:
    std::array<std::atomic<float>, ParamCount> values{};
    IComponentHandler* handler = nullptr;
    IHostApplication* host = nullptr;
    IConnectionPoint* peer = nullptr;
    // NAM slot status for the editor (UI thread only, but guarded for safety)
    struct NamStatus { std::string path, name, detail; bool ok = false; int latency = 0; };
    std::mutex namMutex; NamStatus nam; std::atomic<int> namSeq{0};
    Controller() { for (int i = 0; i < ParamCount; ++i) values[i] = float(params()[i].defNorm()); }
    ~Controller() { if (handler) handler->release(); if (host) host->release(); }
    ZOMBI_REFS
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (same(iid, IConnectionPoint_iid)) return provide(obj, static_cast<IConnectionPoint*>(this));
        return provide(obj, same(iid, IEditController_iid) || same(iid, IPluginBase_iid) || same(iid, FUnknown_iid) ? static_cast<IEditController*>(this) : nullptr);
    }
    tresult PLUGIN_API initialize(FUnknown* ctx) override {
        if (ctx && !host) ctx->queryInterface(IHostApplication_iid, (void**)&host);
        return kResultOk;
    }
    tresult PLUGIN_API terminate() override { peer = nullptr; if (host) { host->release(); host = nullptr; } return setComponentHandler(nullptr); }
    tresult PLUGIN_API setComponentState(IBStream* s) override {
        State st{}; std::string path;
        if (!readState(s, st, &path)) return kResultFalse;
        for (int i = 0; i < StateCount; ++i) values[i] = st[i];
        // show the preset's model straight away; the processor's report follows
        NamStatus ns; ns.path = path;
        if (!path.empty()) {
            zdsp::nam::ModelInfo info; std::string err;
            ns.ok = zdsp::nam::peekInfo(path, info, err);
            ns.name = ns.ok ? info.name : "model missing"; ns.detail = ns.ok ? info.gear : err;
        }
        { std::lock_guard<std::mutex> lock(namMutex); ns.latency = nam.latency; nam = ns; }
        ++namSeq;
        return kResultOk;
    }

    // ---- IConnectionPoint
    tresult PLUGIN_API connect(IConnectionPoint* other) override {
        if (!other) return kInvalidArgument;
        peer = other;
        if (IMessage* m = newMessage(host, kMsgNamQuery)) { peer->notify(m); m->release(); }
        return kResultOk;
    }
    tresult PLUGIN_API disconnect(IConnectionPoint* other) override { if (peer == other) peer = nullptr; return kResultOk; }
    tresult PLUGIN_API notify(IMessage* msg) override {
        if (!msg || !msg->getMessageID() || std::strcmp(msg->getMessageID(), kMsgNamInfo)) return kResultFalse;
        auto* a = msg->getAttributes();
        NamStatus ns; int64 ok = 0, lat = 0;
        ns.path = getText(a, "path"); ns.name = getText(a, "name"); ns.detail = getText(a, "detail");
        if (a) { a->getInt("ok", ok); a->getInt("latency", lat); }
        ns.ok = ok != 0; ns.latency = int(lat);
        bool latencyChanged;
        { std::lock_guard<std::mutex> lock(namMutex); latencyChanged = ns.latency != nam.latency; nam = ns; }
        ++namSeq;
        if (latencyChanged && handler) handler->restartComponent(kLatencyChanged);
        return kResultOk;
    }
    // Editor: ask the processor to load a .nam file (empty path = unload).
    // Returns false when the host never connected processor and controller.
    bool requestNamLoad(const std::string& path) {
        if (!peer) return false;
        IMessage* m = newMessage(host, kMsgNamLoad);
        if (!m) return false;
        setText(m->getAttributes(), "path", path);
        peer->notify(m); m->release();
        return true;
    }
    NamStatus namStatus() { std::lock_guard<std::mutex> lock(namMutex); return nam; }
    tresult PLUGIN_API setState(IBStream*) override { return kResultOk; }
    tresult PLUGIN_API getState(IBStream*) override { return kResultOk; }
    int32 PLUGIN_API getParameterCount() override { return ParamCount; }
    tresult PLUGIN_API getParameterInfo(int32 id, ParameterInfo& info) override {
        if (id < 0 || id >= ParamCount) return kInvalidArgument;
        const ParamDef& p = params()[id];
        info = {}; info.id = ParamID(id);
        info.stepCount = p.map == Map::Switch ? 1 : 0;
        info.defaultNormalizedValue = p.defNorm();
        info.unitId = 0;  // root unit
        if (id == InputPeak) info.flags = ParameterInfo::kIsReadOnly | ParameterInfo::kIsHidden;
        else info.flags = ParameterInfo::kCanAutomate | (id == Bypass ? ParameterInfo::kIsBypass : 0);
        label(info.title, p.title); label(info.shortTitle, p.title); label(info.units, p.unit);
        return kResultOk;
    }
    tresult PLUGIN_API getParamStringByValue(ParamID id, ParamValue value, String128 dst) override {
        if (id >= uint32(ParamCount) || !dst) return kInvalidArgument;
        char buf[64]; formatValue(int(id), value, buf, sizeof buf, false); label(dst, buf); return kResultOk;
    }
    tresult PLUGIN_API getParamValueByString(ParamID id, TChar* str, ParamValue& value) override {
        if (id >= uint32(ParamCount) || !str) return kInvalidArgument;
        char buf[128]{}; for (int i = 0; i < 127 && str[i]; ++i) buf[i] = str[i] < 128 ? char(str[i]) : ' ';
        const ParamDef& p = params()[id];
        if (p.map == Map::Switch) {
            if (!std::strcmp(buf, "On") || !std::strcmp(buf, "1") || !std::strcmp(buf, switchText(int(id), true))) { value = 1; return kResultOk; }
            if (!std::strcmp(buf, "Off") || !std::strcmp(buf, "0") || !std::strcmp(buf, switchText(int(id), false))) { value = 0; return kResultOk; }
            return kResultFalse;
        }
        char* end = nullptr; const double plain = std::strtod(buf, &end);
        if (end == buf || !std::isfinite(plain)) return kResultFalse;
        value = p.toNorm(plain); return kResultOk;
    }
    ParamValue PLUGIN_API normalizedParamToPlain(ParamID id, ParamValue v) override { return id < uint32(ParamCount) ? params()[id].toPlain(v) : 0; }
    ParamValue PLUGIN_API plainParamToNormalized(ParamID id, ParamValue v) override { return id < uint32(ParamCount) ? params()[id].toNorm(v) : 0; }
    ParamValue PLUGIN_API getParamNormalized(ParamID id) override { return id < uint32(ParamCount) ? values[id].load() : 0; }
    tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue v) override {
        if (id >= uint32(ParamCount) || !std::isfinite(v)) return kInvalidArgument;
        values[id] = float(std::clamp(v, 0.0, 1.0)); return kResultOk;
    }
    tresult PLUGIN_API setComponentHandler(IComponentHandler* h) override {
        if (h) h->addRef();
        if (handler) handler->release();
        handler = h; return kResultOk;
    }
    IPlugView* PLUGIN_API createView(FIDString name) override;
    // editor gestures
    void begin(int id) { if (handler) handler->beginEdit(ParamID(id)); }
    void perform(int id, float v) { values[id] = v; if (handler) handler->performEdit(ParamID(id), v); }
    void end(int id) { if (handler) handler->endEdit(ParamID(id)); }
};
} // namespace zombi
