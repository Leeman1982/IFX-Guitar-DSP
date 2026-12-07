#pragma once
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "Params.hpp"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace zombi {
using namespace Steinberg;
using namespace Steinberg::Vst;

// 2.x gets new class IDs: its parameters and sound differ completely from 1.0,
// so old sessions must not silently load into it.
DECLARE_UID(processorID, 0x5A6F6D62, 0x69535332, 0x9F1C4E27, 0xB80D3A61)
DECLARE_UID(controllerID, 0x5A6F6D62, 0x69535332, 0x43A87D10, 0x6E2B91C4)
constexpr const char* kVersion = "2.0.0";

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
using State = std::array<float, StateCount>;
constexpr uint32_t kMagic = 0x3253535A, kStateVersion = 1;
inline State defaultState() { State s{}; for (int i = 0; i < StateCount; ++i) s[i] = float(params()[i].defNorm()); return s; }
inline bool readState(IBStream* stream, State& out) {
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
    out = s; return true;
}
inline tresult writeState(IBStream* stream, const State& s) {
    if (!stream) return kInvalidArgument;
    const uint32_t head[3] = {kMagic, kStateVersion, uint32_t(StateCount)};
    int32 wrote = 0;
    if (stream->write(const_cast<uint32_t*>(head), sizeof head, &wrote) != kResultOk || wrote != sizeof head) return kResultFalse;
    if (stream->write(const_cast<float*>(s.data()), sizeof(float) * StateCount, &wrote) != kResultOk || wrote != int32(sizeof(float) * StateCount)) return kResultFalse;
    return kResultOk;
}

IComponent* newProcessor();
IEditController* newController();
} // namespace zombi
