#include "Common.hpp"
namespace zombi {
class Factory final : public IPluginFactory2 {
public:
    ZOMBI_REFS
    tresult PLUGIN_API queryInterface(const TUID iid,void** obj) override {
        return provide(obj,same(iid,IPluginFactory2_iid)||same(iid,IPluginFactory_iid)||same(iid,FUnknown_iid)?this:nullptr);
    }
    int32 PLUGIN_API countClasses() override { return 2; }
    tresult PLUGIN_API getFactoryInfo(PFactoryInfo* info) override {
        if(!info) return kInvalidArgument;
        *info=PFactoryInfo("ZOMBI SS","https://github.com/Leeman1982/IFX-Guitar-DSP","",0); return kResultOk;
    }
    tresult PLUGIN_API getClassInfo(int32 i,PClassInfo* info) override {
        if(!info || i<0 || i>1) return kInvalidArgument;
        *info=PClassInfo(i?controllerID:processorID,PClassInfo::kManyInstances,i?kVstComponentControllerClass:kVstAudioEffectClass,
                         i?"ZOMBI SS Controller":"ZOMBI SS Multi-Effect"); return kResultOk;
    }
    tresult PLUGIN_API getClassInfo2(int32 i,PClassInfo2* info) override {
        if(!info || i<0 || i>1) return kInvalidArgument;
        *info=PClassInfo2(i?controllerID:processorID,PClassInfo::kManyInstances,i?kVstComponentControllerClass:kVstAudioEffectClass,
            i?"ZOMBI SS Controller":"ZOMBI SS Multi-Effect",i?0:kDistributable,i?"":"Fx|Distortion|Amp Simulator|Delay",
            "ZOMBI SS",kVersion,kVstVersionString); return kResultOk;
    }
    tresult PLUGIN_API createInstance(FIDString cid,FIDString iid,void** result) override {
        if(!result) return kInvalidArgument;
        *result=nullptr;
        FUnknown* obj=nullptr;
        if(same(cid,processorID)) obj=newProcessor();
        else if(same(cid,controllerID)) obj=newController();
        else return kNoInterface;
        auto r=obj->queryInterface(iid,result); obj->release(); return r;
    }
};
}
extern "C" SMTG_EXPORT_SYMBOL Steinberg::IPluginFactory* PLUGIN_API GetPluginFactory(){ return new zombi::Factory; }
#ifdef _WIN32
extern "C" SMTG_EXPORT_SYMBOL bool InitDll(){ return true; }
extern "C" SMTG_EXPORT_SYMBOL bool ExitDll(){ return true; }
#else
extern "C" SMTG_EXPORT_SYMBOL bool ModuleEntry(void*){ return true; }
extern "C" SMTG_EXPORT_SYMBOL bool ModuleExit(){ return true; }
#endif
