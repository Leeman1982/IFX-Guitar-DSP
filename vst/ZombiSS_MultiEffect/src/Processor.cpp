#include "Common.hpp"
#include <mutex>

namespace zombi {
class Processor final : public IComponent, public IAudioProcessor, public IProcessContextRequirements {
    Engine engine;
    SpeakerArrangement in=SpeakerArr::kStereo, out=SpeakerArr::kStereo;
    bool inputActive=true, outputActive=true;
    double rate=48000.;
    std::vector<std::array<double,2>> dry;
    unsigned dryIndex=0;
    std::array<std::atomic<int>,count> published{};
    std::mutex stateMutex;
    Settings restored{};
    std::atomic<bool> pending{false};
    void change(int id,int pos) {
        engine.set(id,pos); published[id].store(pos,std::memory_order_relaxed);
    }
    void consumeRestore() {
        if(!pending.load(std::memory_order_acquire)) return;
        std::unique_lock<std::mutex> lock(stateMutex,std::try_to_lock);
        if(!lock.owns_lock()) return;
        for(int i=0;i<count;++i) change(i,restored[i]);
        pending.store(false,std::memory_order_release);
    }
    template<class T> void render(ProcessData& d,int from,int to) {
        auto get=[](AudioBusBuffers& bus,int c)->T* {
            if(c>=bus.numChannels) return nullptr;
            if constexpr(sizeof(T)==4) return bus.channelBuffers32 ? bus.channelBuffers32[c] : nullptr;
            else return bus.channelBuffers64 ? bus.channelBuffers64[c] : nullptr;
        };
        T *left=nullptr,*right=nullptr,*a=nullptr,*b=nullptr;
        bool mono=true;
        if(inputActive && d.numInputs && d.inputs) {
            auto& bus=d.inputs[0]; mono=bus.numChannels<=1;
            if(!(bus.silenceFlags&1)) left=get(bus,0);
            if(!(bus.silenceFlags&2)) right=get(bus,1);
        }
        if(outputActive && d.numOutputs && d.outputs) { a=get(d.outputs[0],0); b=get(d.outputs[0],1); }
        for(int n=from;n<to;++n) {
            const T l=left?left[n]:T(0), r=mono?l:(right?right[n]:T(0));
            std::array<double,2> clean{double(l),double(r)};
            if(!dry.empty()) { clean.swap(dry[dryIndex]); if(++dryIndex==dry.size()) dryIndex=0; }
            float wet=engine.tick(static_cast<float>(l));
            if(a) a[n]=engine.settings[bypass]?T(clean[0]):T(wet);
            if(b) b[n]=engine.settings[bypass]?T(clean[1]):T(wet);
        }
    }
public:
    Processor() { for(int i=0;i<count;++i) published[i]=engine.settings[i]; }
    ZOMBI_REFS
    tresult PLUGIN_API queryInterface(const TUID iid,void** obj) override {
        if(same(iid,IAudioProcessor_iid)) return provide(obj,static_cast<IAudioProcessor*>(this));
        if(same(iid,IProcessContextRequirements_iid)) return provide(obj,static_cast<IProcessContextRequirements*>(this));
        if(same(iid,IComponent_iid)||same(iid,FUnknown_iid)||same(iid,IPluginBase_iid))
            return provide(obj,static_cast<IComponent*>(this));
        return provide(obj,nullptr);
    }
    tresult PLUGIN_API initialize(FUnknown*) override { return kResultOk; }
    tresult PLUGIN_API terminate() override { return kResultOk; }
    tresult PLUGIN_API getControllerClassId(TUID dst) override { std::memcpy(dst,controllerID,16); return kResultOk; }
    tresult PLUGIN_API setIoMode(IoMode) override { return kResultOk; }
    int32 PLUGIN_API getBusCount(MediaType type,BusDirection dir) override { return type==kAudio && (dir==kInput||dir==kOutput); }
    tresult PLUGIN_API getBusInfo(MediaType type,BusDirection dir,int32 index,BusInfo& info) override {
        if(!getBusCount(type,dir)||index!=0) return kInvalidArgument;
        info={}; info.mediaType=kAudio; info.direction=dir; info.busType=kMain; info.flags=BusInfo::kDefaultActive;
        info.channelCount=(dir==kInput?in:out)==SpeakerArr::kMono?1:2;
        label(info.name,dir==kInput?"Guitar input":"Pedal output"); return kResultOk;
    }
    tresult PLUGIN_API getRoutingInfo(RoutingInfo&,RoutingInfo&) override { return kNotImplemented; }
    tresult PLUGIN_API activateBus(MediaType type,BusDirection dir,int32 index,TBool on) override {
        if(!getBusCount(type,dir)||index!=0) return kInvalidArgument;
        (dir==kInput?inputActive:outputActive)=on!=0; return kResultOk;
    }
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* i,int32 ni,SpeakerArrangement* o,int32 no) override {
        auto valid=[](SpeakerArrangement a){ return a==SpeakerArr::kMono || a==SpeakerArr::kStereo; };
        if(ni!=1||no!=1||!i||!o||!valid(*i)||!valid(*o)) return kResultFalse;
        in=*i; out=*o; return kResultOk;
    }
    tresult PLUGIN_API getBusArrangement(BusDirection dir,int32 index,SpeakerArrangement& arr) override {
        if(index!=0 || !getBusCount(kAudio,dir)) return kInvalidArgument;
        arr=dir==kInput?in:out; return kResultOk;
    }
    tresult PLUGIN_API setActive(TBool on) override {
        if(on) { consumeRestore(); engine.reset(); dryIndex=0; std::fill(dry.begin(),dry.end(),std::array<double,2>{}); }
        return kResultOk;
    }
    tresult PLUGIN_API setState(IBStream* s) override {
        Settings tmp{}; if(!readState(s,tmp)) return kResultFalse;
        std::lock_guard<std::mutex> lock(stateMutex); restored=tmp; pending.store(true,std::memory_order_release);
        return kResultOk;
    }
    tresult PLUGIN_API getState(IBStream* s) override {
        Settings tmp{};
        { std::lock_guard<std::mutex> lock(stateMutex);
          if(pending.load()) tmp=restored; else for(int i=0;i<count;++i) tmp[i]=published[i].load(); }
        return writeState(s,tmp);
    }
    tresult PLUGIN_API canProcessSampleSize(int32 size) override { return size==kSample32||size==kSample64?kResultOk:kResultFalse; }
    uint32 PLUGIN_API getLatencySamples() override { return engine.latency; }
    uint32 PLUGIN_API getProcessContextRequirements() override { return 0; }
    tresult PLUGIN_API setupProcessing(ProcessSetup& s) override {
        if(!std::isfinite(s.sampleRate)||s.sampleRate<8000||s.sampleRate>384000||canProcessSampleSize(s.symbolicSampleSize)!=kResultOk) return kResultFalse;
        rate=s.sampleRate; engine.prepare(rate); dry.assign(engine.latency,{}); dryIndex=0; return kResultOk;
    }
    tresult PLUGIN_API setProcessing(TBool) override { return kResultOk; }
    uint32 PLUGIN_API getTailSamples() override {
        const auto& map=layout();
        int sw=map.enable[FX_DELAY];
        double seconds=.25; // includes filters and both chorus taps
        if(published[sw].load()) {
            int time=sw+1+DL_TIME, fb=sw+1+DL_FEEDBACK;
            double feedback=map.controls[fb].plain(published[fb].load());
            int repeats=feedback>0 ? 1+int(std::ceil(std::log(1.e-8)/std::log(feedback))) : 1;
            seconds+=.001*map.controls[time].plain(published[time].load())*repeats;
        }
        return static_cast<uint32>(std::ceil(rate*seconds))+engine.latency;
    }
    tresult PLUGIN_API process(ProcessData& d) override {
        consumeRestore();
        if(d.numSamples<0 || canProcessSampleSize(d.symbolicSampleSize)!=kResultOk) return kInvalidArgument;
        struct Cursor { IParamValueQueue* q=nullptr; int index=0,total=0,offset=0; double value=0;
            void advance() {
                while(index<total) if(q->getPoint(index++,offset,value)==kResultOk && std::isfinite(value)) return;
                q=nullptr;
            }
        };
        std::array<Cursor,count> cursors{};
        std::array<int,count> ids{}; int used=0;
        if(auto* changes=d.inputParameterChanges) {
            for(int j=0;j<changes->getParameterCount();++j) {
                auto* q=changes->getParameterData(j); if(!q) continue;
                auto id=q->getParameterId(); if(id>=count||cursors[id].q) continue;
                auto& c=cursors[id]; c.q=q; c.total=q->getPointCount(); c.advance();
                if(c.q) ids[used++]=id;
            }
        }
        int start=0;
        if(d.numOutputs && d.outputs) d.outputs[0].silenceFlags=0;
        do {
            int end=d.numSamples;
            for(int j=0;j<used;++j) {
                int id=ids[j]; auto& c=cursors[id];
                while(c.q && c.offset<=start) {
                    change(id,layout().controls[id].position(c.value)); c.advance();
                }
                if(c.q) end=std::min(end,c.offset);
            }
            if(d.symbolicSampleSize==kSample32) render<float>(d,start,end);
            else render<double>(d,start,end);
            start=end;
        } while(start<d.numSamples);
        return kResultOk;
    }
};
IComponent* newProcessor(){ return new Processor; }
}
