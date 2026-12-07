#pragma once
#include "Common.hpp"
namespace zombi {
class Controller final : public IEditController {
public:
    std::array<std::atomic<float>, ParamCount> values{};
    IComponentHandler* handler = nullptr;
    Controller() { for (int i = 0; i < ParamCount; ++i) values[i] = float(params()[i].defNorm()); }
    ~Controller() { if (handler) handler->release(); }
    ZOMBI_REFS
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        return provide(obj, same(iid, IEditController_iid) || same(iid, IPluginBase_iid) || same(iid, FUnknown_iid) ? this : nullptr);
    }
    tresult PLUGIN_API initialize(FUnknown*) override { return kResultOk; }
    tresult PLUGIN_API terminate() override { return setComponentHandler(nullptr); }
    tresult PLUGIN_API setComponentState(IBStream* s) override {
        State st{}; if (!readState(s, st)) return kResultFalse;
        for (int i = 0; i < StateCount; ++i) values[i] = st[i];
        return kResultOk;
    }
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
            if (!std::strcmp(buf, "On") || !std::strcmp(buf, "1")) { value = 1; return kResultOk; }
            if (!std::strcmp(buf, "Off") || !std::strcmp(buf, "0")) { value = 0; return kResultOk; }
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
