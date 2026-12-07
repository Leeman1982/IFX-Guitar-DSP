#pragma once
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "Engine.hpp"
#include <atomic>
#include <memory>

namespace zombi {
using namespace Steinberg;
using namespace Steinberg::Vst;
DECLARE_UID(processorID,0x7F1312B0,0x024A4989,0xB4D6CB49,0xA19B2110)
DECLARE_UID(controllerID,0x45B86D0B,0x61A84B5C,0xBD79C248,0xDD3436FC)
inline bool same(const char* a,const char* b) { return a && b && std::memcmp(a,b,16)==0; }
inline tresult provide(void** out, FUnknown* obj) {
    if(!out) return kInvalidArgument;
    *out=obj; if(!obj) return kNoInterface;
    obj->addRef(); return kResultOk;
}
#define ZOMBI_REFS \
    private: std::atomic<uint32> references{1}; \
    public: uint32 PLUGIN_API addRef() override { return ++references; } \
    uint32 PLUGIN_API release() override { auto n=--references; if(n==0) delete this; return n; }
inline void label(String128 dst,const char* src) {
    int n=0; for(;src[n] && n<127;++n) dst[n]=static_cast<unsigned char>(src[n]); dst[n]=0;
}
inline bool readState(IBStream* stream,Settings& out) {
    if(!stream) return false;
    std::array<uint32_t,count+2> words{};
    int32 got=0;
    if(stream->read(words.data(),sizeof words,&got)!=kResultOk || got!=sizeof words ||
       words[0]!=0x3153535A || words[1]!=count) return false;
    for(int id=0;id<count;++id)
        if(words[id+2]>static_cast<unsigned>(layout().controls[id].steps)) return false;
    for(int id=0;id<count;++id) out[id]=int(words[id+2]);
    return true;
}
inline tresult writeState(IBStream* stream,const Settings& values) {
    if(!stream) return kInvalidArgument;
    std::array<uint32_t,count+2> words{0x3153535A,count};
    std::copy(values.begin(),values.end(),words.begin()+2);
    int32 wrote=0;
    return stream->write(words.data(),sizeof words,&wrote)==kResultOk && wrote==sizeof words ? kResultOk:kResultFalse;
}
inline void displayValue(int id,int pos,char* dst,size_t capacity,bool units) {
    const auto& c=layout().controls[id];
    if(c.steps==1) { std::snprintf(dst,capacity,"%s",pos?"On":"Off"); return; }
    char number[40]; std::snprintf(number,sizeof number,"%.2f",c.plain(pos));
    char* end=number+std::strlen(number)-1;
    while(end>number && *end=='0') *end--=0;
    if(*end=='.') *end=0;
    std::snprintf(dst,capacity,"%s%s%s",number,units && *c.unit?" ":"",units?c.unit:"");
}
IComponent* newProcessor();
IEditController* newController();
}
