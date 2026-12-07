#pragma once
#include "Common.hpp"
#include <cstdlib>
namespace zombi {
class Controller final : public IEditController {
public:
    Settings values=layout().defaults;
    IComponentHandler* handler=nullptr;
    ~Controller(){ if(handler) handler->release(); }
    ZOMBI_REFS
    tresult PLUGIN_API queryInterface(const TUID iid,void** obj) override {
        return provide(obj,same(iid,IEditController_iid)||same(iid,IPluginBase_iid)||same(iid,FUnknown_iid)?this:nullptr);
    }
    tresult PLUGIN_API initialize(FUnknown*) override { return kResultOk; }
    tresult PLUGIN_API terminate() override { return setComponentHandler(nullptr); }
    tresult PLUGIN_API setComponentState(IBStream* s) override { return readState(s,values)?kResultOk:kResultFalse; }
    tresult PLUGIN_API setState(IBStream*) override { return kNotImplemented; }
    tresult PLUGIN_API getState(IBStream*) override { return kNotImplemented; }
    int32 PLUGIN_API getParameterCount() override { return count; }
    tresult PLUGIN_API getParameterInfo(int32 id,ParameterInfo& info) override {
        if(id<0||id>=count) return kInvalidArgument;
        const auto& c=layout().controls[id];
        info={}; info.id=id; info.stepCount=c.steps; info.defaultNormalizedValue=double(c.initial)/c.steps;
        info.flags=ParameterInfo::kCanAutomate | (id==bypass?ParameterInfo::kIsBypass:0);
        label(info.title,c.title); label(info.shortTitle,c.title); label(info.units,c.unit); return kResultOk;
    }
    tresult PLUGIN_API getParamStringByValue(ParamID id,ParamValue value,String128 dst) override {
        if(id>=count||!dst) return kInvalidArgument;
        char buf[64]; displayValue(id,layout().controls[id].position(value),buf,sizeof buf,false);
        label(dst,buf); return kResultOk;
    }
    tresult PLUGIN_API getParamValueByString(ParamID id,TChar* str,ParamValue& value) override {
        if(id>=count||!str) return kInvalidArgument;
        char buf[128]{}; for(int i=0;i<127 && str[i];++i) buf[i]=str[i]<128?char(str[i]):' ';
        const auto& c=layout().controls[id];
        if(c.steps==1 && !std::strcmp(buf,"On")) { value=1; return kResultOk; }
        if(c.steps==1 && !std::strcmp(buf,"Off")) { value=0; return kResultOk; }
        char* end=nullptr; double plain=std::strtod(buf,&end);
        if(end==buf || !std::isfinite(plain)) return kResultFalse;
        while(*end==' ') ++end;
        if(*end && std::strcmp(end,c.unit)) return kResultFalse;
        value=plainParamToNormalized(id,plain); return kResultOk;
    }
    ParamValue PLUGIN_API normalizedParamToPlain(ParamID id,ParamValue v) override {
        if(id>=count) return 0; const auto& c=layout().controls[id]; return c.plain(c.position(v));
    }
    ParamValue PLUGIN_API plainParamToNormalized(ParamID id,ParamValue v) override {
        if(id>=count) return 0; const auto& c=layout().controls[id]; return double(c.position((v-c.low)/(c.high-c.low)))/c.steps;
    }
    ParamValue PLUGIN_API getParamNormalized(ParamID id) override {
        return id<count?double(values[id])/layout().controls[id].steps:0;
    }
    tresult PLUGIN_API setParamNormalized(ParamID id,ParamValue v) override {
        if(id>=count||!std::isfinite(v)) return kInvalidArgument;
        values[id]=layout().controls[id].position(v); return kResultOk;
    }
    tresult PLUGIN_API setComponentHandler(IComponentHandler* h) override {
        if(h) h->addRef(); if(handler) handler->release(); handler=h; return kResultOk;
    }
    IPlugView* PLUGIN_API createView(FIDString name) override;
};
}
