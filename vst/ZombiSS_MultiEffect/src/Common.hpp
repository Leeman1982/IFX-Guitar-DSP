#pragma once
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "Params.hpp"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

namespace zombi {
using namespace Steinberg;
using namespace Steinberg::Vst;

// 2.x gets new class IDs: its parameters and sound differ completely from 1.0,
// so old sessions must not silently load into it.
DECLARE_UID(processorID, 0x5A6F6D62, 0x69535332, 0x9F1C4E27, 0xB80D3A61)
DECLARE_UID(controllerID, 0x5A6F6D62, 0x69535332, 0x43A87D10, 0x6E2B91C4)
constexpr const char* kVersion = "2.1.0";

inline bool same(const char* a, const char* b) { return a && b && std::memcmp(a, b, 16) == 0; }
inline tresult provide(void** out, FUnknown* obj) {
    if (!out) return kInvalidArgument;
    *out = obj; if (!obj) return kNoInterface;
    obj->addRef(); return kResultOk;
}
#define ZOMBI_REFS \
    private: std::atomic<uint32> references{1}; \
    public: uint32 PLUGIN_API addRef() override { return ++references; } \
    uint32 PLUGIN_API release() override { auto n = --references; if (n == 0) delete this; return n; }

inline void label(String128 dst, const char* src) {
    int n = 0; for (; src[n] && n < 127; ++n) dst[n] = static_cast<unsigned char>(src[n]); dst[n] = 0;
}

// State: 'ZSS2', version, count, then `count` normalized floats. Unknown extra
// values are ignored and missing ones keep their defaults (forward compatible).
// 2.1 appends an optional trailer: 'NAMP', byte length, UTF-8 path of the NAM
// model file. 2.0 stops reading after the floats, so it still loads 2.1 states.
using State = std::array<float, StateCount>;
constexpr uint32_t kMagic = 0x3253535A, kStateVersion = 1, kNamMagic = 0x504D414E;
inline State defaultState() { State s{}; for (int i = 0; i < StateCount; ++i) s[i] = float(params()[i].defNorm()); return s; }
inline bool readState(IBStream* stream, State& out, std::string* namPath = nullptr) {
    if (!stream) return false;
    uint32_t head[3]{}; int32 got = 0;
    if (stream->read(head, sizeof head, &got) != kResultOk || got != sizeof head) return false;
    if (head[0] != kMagic || head[1] != kStateVersion || head[2] == 0 || head[2] > 4096) return false;
    State s = defaultState();
    for (uint32_t i = 0; i < head[2]; ++i) {
        float v = 0;
        if (stream->read(&v, sizeof v, &got) != kResultOk || got != sizeof v) return false;
        if (i < uint32_t(StateCount)) { if (!std::isfinite(v)) return false; s[i] = std::clamp(v, 0.f, 1.f); }
    }
    out = s;
    if (namPath) {
        namPath->clear();
        uint32_t t[2]{};
        if (stream->read(t, sizeof t, &got) == kResultOk && got == sizeof t && t[0] == kNamMagic && t[1] <= 32768) {
            std::string p(t[1], '\0');
            if (t[1] == 0 || (stream->read(&p[0], int32(t[1]), &got) == kResultOk && got == int32(t[1]))) *namPath = p;
        }
    }
    return true;
}
inline tresult writeState(IBStream* stream, const State& s, const std::string& namPath = {}) {
    if (!stream) return kInvalidArgument;
    const uint32_t head[3] = {kMagic, kStateVersion, uint32_t(StateCount)};
    int32 wrote = 0;
    if (stream->write(const_cast<uint32_t*>(head), sizeof head, &wrote) != kResultOk || wrote != sizeof head) return kResultFalse;
    if (stream->write(const_cast<float*>(s.data()), sizeof(float) * StateCount, &wrote) != kResultOk || wrote != int32(sizeof(float) * StateCount)) return kResultFalse;
    if (!namPath.empty() && namPath.size() <= 32768) {
        const uint32_t t[2] = {kNamMagic, uint32_t(namPath.size())};
        if (stream->write(const_cast<uint32_t*>(t), sizeof t, &wrote) != kResultOk || wrote != sizeof t) return kResultFalse;
        if (stream->write(const_cast<char*>(namPath.data()), int32(namPath.size()), &wrote) != kResultOk || wrote != int32(namPath.size())) return kResultFalse;
    }
    return kResultOk;
}

// Processor <-> controller messages for the NAM slot (VST3 IConnectionPoint).
constexpr const char* kMsgNamLoad = "ZSS.NamLoad";    // ctrl -> proc: binary "path" (UTF-8, empty = unload)
constexpr const char* kMsgNamQuery = "ZSS.NamQuery";  // ctrl -> proc: resend info
constexpr const char* kMsgNamInfo = "ZSS.NamInfo";    // proc -> ctrl: "path","name","detail" (binary UTF-8), int "ok", int "latency"
inline IMessage* newMessage(IHostApplication* host, const char* id) {
    if (!host) return nullptr;
    TUID cid; std::memcpy(cid, IMessage_iid, 16);
    TUID iid; std::memcpy(iid, IMessage_iid, 16);
    void* obj = nullptr;
    if (host->createInstance(cid, iid, &obj) != kResultOk || !obj) return nullptr;
    auto* m = static_cast<IMessage*>(obj); m->setMessageID(id); return m;
}
inline void setText(IAttributeList* a, const char* key, const std::string& v) { if (a) a->setBinary(key, v.data(), uint32(v.size())); }
inline std::string getText(IAttributeList* a, const char* key) {
    const void* d = nullptr; uint32 n = 0;
    if (!a || a->getBinary(key, d, n) != kResultOk || !d) return {};
    return std::string(static_cast<const char*>(d), n);
}

IComponent* newProcessor();
IEditController* newController();
} // namespace zombi
