// Loads the released VST3 module through its public ABI. The reference is a
// separately compiled copy of the upstream C files and the normal I2S callback.
#include "Common.hpp"
#include <cstdlib>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#else
#include <dlfcn.h>
#endif
using namespace zombi;
#define CHECK(expr) do { if(!(expr)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#expr); std::exit(1); } } while(0)
#define OK(expr) CHECK((expr)==kResultOk)
#define MOCK_REFS \
    uint32 PLUGIN_API addRef() override { return 1; } \
    uint32 PLUGIN_API release() override { return 1; } \
    tresult PLUGIN_API queryInterface(const TUID,void** obj) override { *obj=nullptr; return kNoInterface; }

struct Queue final : IParamValueQueue {
    MOCK_REFS
    ParamID id=0;
    std::vector<std::pair<int,double>> points;
    ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override { return int(points.size()); }
    tresult PLUGIN_API getPoint(int32 i,int32& off,double& v) override { off=points.at(i).first; v=points.at(i).second; return kResultOk; }
    tresult PLUGIN_API addPoint(int32 off,double v,int32& i) override { i=getPointCount(); points.emplace_back(off,v); return kResultOk; }
};
struct Changes final : IParameterChanges {
    MOCK_REFS
    std::vector<Queue> list;
    int32 PLUGIN_API getParameterCount() override { return int(list.size()); }
    IParamValueQueue* PLUGIN_API getParameterData(int32 i) override { return &list.at(i); }
    IParamValueQueue* PLUGIN_API addParameterData(const ParamID& id,int32& idx) override {
        for(int i=0;i<getParameterCount();++i) if(list[i].id==id){ idx=i; return &list[i]; }
        idx=getParameterCount(); list.emplace_back(); list.back().id=id; return &list.back();
    }
    void put(int id,int sample,double value) { int32 idx; addParameterData(id,idx)->addPoint(sample,value,idx); }
};
struct Stream final : IBStream {
    MOCK_REFS
    std::vector<unsigned char> bytes; size_t pos=0;
    tresult PLUGIN_API read(void* buf,int32 n,int32* got) override {
        size_t len=std::min<size_t>(n,bytes.size()-pos); std::memcpy(buf,bytes.data()+pos,len); pos+=len;
        if(got) *got=int(len); return len==size_t(n)?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API write(void* buf,int32 n,int32* put) override {
        bytes.resize(std::max(bytes.size(),pos+n)); std::memcpy(bytes.data()+pos,buf,n); pos+=n;
        if(put) *put=n; return kResultOk;
    }
    tresult PLUGIN_API seek(int64 p,int32 mode,int64* result) override {
        auto i=(mode==1?int64(pos):mode==2?int64(bytes.size()):0)+p;
        if(i<0||size_t(i)>bytes.size()) return kInvalidArgument; pos=i; if(result) *result=i; return kResultOk;
    }
    tresult PLUGIN_API tell(int64* p) override { *p=pos; return kResultOk; }
};
struct Host {
    IComponent* comp=nullptr; IAudioProcessor* dsp=nullptr; IEditController* ctrl=nullptr;
    Host(IPluginFactory* f) {
        PClassInfo info; OK(f->getClassInfo(0,&info)); OK(f->createInstance(info.cid,IComponent_iid,(void**)&comp));
        OK(comp->initialize(nullptr)); OK(comp->queryInterface(IAudioProcessor_iid,(void**)&dsp));
        TUID cid; OK(comp->getControllerClassId(cid)); OK(f->createInstance(cid,IEditController_iid,(void**)&ctrl));
        OK(ctrl->initialize(nullptr)); CHECK(ctrl->getParameterCount()==43);
    }
    void setup(double rate,int size=kSample32,int in=2,int out=2){
        auto a=in==1?SpeakerArr::kMono:SpeakerArr::kStereo,b=out==1?SpeakerArr::kMono:SpeakerArr::kStereo;
        OK(dsp->setBusArrangements(&a,1,&b,1)); ProcessSetup s{kRealtime,size,512,rate}; OK(dsp->setupProcessing(s));
        OK(comp->activateBus(kAudio,kInput,0,true)); OK(comp->activateBus(kAudio,kOutput,0,true));
        OK(comp->setActive(true)); OK(dsp->setProcessing(true));
    }
    void flush(Changes& changes) { ProcessData d; d.inputParameterChanges=&changes; OK(dsp->process(d)); }
    void process(float* left,float* right,float* a,float* b,int n,Changes* changes=nullptr) {
        float* ins[]={left,right}; float* outs[]={a,b}; AudioBusBuffers i,o;
        i.numChannels=right?2:1; o.numChannels=b?2:1; i.channelBuffers32=ins; o.channelBuffers32=outs;
        ProcessData d; d.numInputs=d.numOutputs=1; d.numSamples=n; d.inputs=&i; d.outputs=&o; d.inputParameterChanges=changes;
        OK(dsp->process(d));
    }
    ~Host() { dsp->setProcessing(false); comp->setActive(false); comp->terminate(); ctrl->terminate(); ctrl->release(); dsp->release(); comp->release(); }
};
struct Reference {
    EffectChain chain{};
    Reference(){ EffectChain_Init(&chain); }
    float tick(float x) {
        // Construct and decode the two packed Philips words independently.
        int32_t q=std::clamp<int32_t>(int32_t(std::nearbyint(std::clamp(x,-1.f,1.f)*8388608.f)),-8388608,8388607);
        int32_t raw=int32_t((uint32_t(q)&0xffffffu)<<7);
        float adc=float(int32_t(uint32_t(raw)<<1)>>8)/8388608.f;
        float out=EffectChain_Process(&chain,adc);
        int32_t dac=std::clamp(int32_t(out*8388607.f),-8388608,8388607);
        uint32_t word=(uint32_t(dac)&0xffffffu)<<7;
        return float(int32_t(word<<1)>>8)/8388608.f;
    }
};
void compare(IPluginFactory* factory,int mask,bool variation) {
    Host h(factory); h.setup(48000); CHECK(h.dsp->getLatencySamples()==0);
    Reference ref; Changes init; int next=0;
    for(int fx=0;fx<FX_COUNT;++fx) {
        bool active=mask<0?ref.chain.active[fx]:bool(mask & (1<<fx));
        if(active!=ref.chain.active[fx]) { init.put(next,0,active); EffectChain_ToggleEffect(&ref.chain,fx); }
        ++next;
        for(int p=0;p<ref.chain.paramCount[fx];++p,++next) {
            ParameterInfo info; OK(h.ctrl->getParameterInfo(next,info));
            auto& desc=ref.chain.params[fx][p];
            CHECK(std::abs(h.ctrl->normalizedParamToPlain(next,info.defaultNormalizedValue)-desc.value)<.0001);
            if(variation) {
                double value=(next%3)*.5; init.put(next,0,value);
                EffectChain_SetParam(&ref.chain,fx,p,float(h.ctrl->normalizedParamToPlain(next,value)));
            }
        }
    }
    h.flush(init);
    constexpr int length=36513;
    uint32_t seed=0x12345678; int block=0;
    for(int pos=0;pos<length;) {
        int sizes[]={1,64,191,17,512,127};
        int n=std::min(sizes[block++%6],length-pos);
        float x[512],r[512],out[512],outR[512];
        for(int j=0;j<n;++j) {
            int i=pos+j; seed=seed*1664525u+1013904223u;
            x[j]=(i<7200 || (i>13800 && i<14200)) ? (int(seed>>9)-4194304)/8388608.f : 0.f;
            if(i==0) x[j]=1.5f; if(i==1) x[j]=-1.25f; if(i==2) x[j]=1.f/16777216.f;
            r[j]=1.f-x[j];
        }
        Changes changes;
        bool automate=variation && n==191;
        if(automate) { changes.put(master,11,.28); changes.put(master,124,.86); }
        h.process(x,r,out,outR,n,automate?&changes:nullptr);
        for(int j=0;j<n;++j) {
            if(automate && j==11) EffectChain_SetMasterVolume(&ref.chain,14/50.f);
            if(automate && j==124) EffectChain_SetMasterVolume(&ref.chain,43/50.f);
            float expected=ref.tick(x[j]);
            CHECK(std::isfinite(out[j]) && expected==out[j] && out[j]==outR[j]);
        }
        pos+=n;
    }
}
void recall(IPluginFactory* f) {
    Host a(f),b(f); a.setup(48000); b.setup(48000);
    Changes all; for(int i=0;i<count;++i) all.put(i,0,(i%7)/6.);
    a.flush(all); Stream state; OK(a.comp->getState(&state)); state.pos=0; OK(b.comp->setState(&state));
    state.pos=0; OK(b.ctrl->setComponentState(&state));
    for(int i=0;i<count;++i) {
        ParameterInfo p; OK(b.ctrl->getParameterInfo(i,p));
        CHECK(std::abs(b.ctrl->getParamNormalized(i)-std::round((i%7)/6.*p.stepCount)/p.stepCount)<1e-9);
    }
    float in[512]{.5f},a0[512],a1[512],b0[512],b1[512];
    a.process(in,in,a0,a1,512); b.process(in,in,b0,b1,512); CHECK(!std::memcmp(a0,b0,sizeof a0));
    state.bytes.resize(8); state.pos=0; CHECK(b.comp->setState(&state)!=kResultOk);
}
void rateCheck(IPluginFactory* f,int rate) {
    Host a(f); a.setup(rate,kSample32,1,2); Changes clean;
    for(int i=0;i<FX_COUNT;++i) clean.put(layout().enable[i],0,0);
    a.flush(clean); std::vector<float> result(1024),right(1024); float x[512]{}; x[0]=.7f;
    a.process(x,nullptr,result.data(),right.data(),512); x[0]=0;
    a.process(x,nullptr,result.data()+512,right.data()+512,512);
    CHECK(result==right); auto peak=std::max_element(result.begin(),result.end())-result.begin();
    CHECK(peak==a.dsp->getLatencySamples() && result[peak]>.04);
    Host b(f); b.setup(rate); Changes pass; pass.put(bypass,0,1); b.flush(pass);
    float l[512]{.25f},r[512]{-.75f},outL[1024],outR[1024];
    b.process(l,r,outL,outR,512); l[0]=r[0]=0; b.process(l,r,outL+512,outR+512,512);
    int delay=b.dsp->getLatencySamples(); CHECK(delay<1024 && outL[delay]==.25f && outR[delay]==-.75f);
}

void delayTiming(IPluginFactory* f,int rate) {
    Host h(f); h.setup(rate,kSample32,1,1);
    Changes settings;
    for(int fx=0;fx<FX_COUNT;++fx) settings.put(layout().enable[fx],0,fx==FX_DELAY);
    settings.put(layout().enable[FX_DELAY]+1+DL_MIX,0,1);
    h.flush(settings);
    std::vector<float> output(rate/2,0.f); float in[256]{.8f}; float peak=0; int position=-1;
    for(int ofs=0;ofs<int(output.size());) {
        const int n=std::min(256,int(output.size())-ofs);
        h.process(in,nullptr,output.data()+ofs,nullptr,n); in[0]=0;
        for(int j=0;j<n;++j) if(output[ofs+j]>peak){ peak=output[ofs+j]; position=ofs+j; }
        ofs+=n;
    }
    CHECK(peak>.08 && std::abs(position-int(h.dsp->getLatencySamples())-int(std::lround(.3*rate)))<=1);
}
void doubleBus(IPluginFactory* f) {
    Host h(f); h.setup(48000,kSample64); Changes change; change.put(bypass,3,1);
    double left[]={.125,.25,0,.1234567891011},right[]={-.125,-.25,-1,-.9876543210123};
    double* channels[]={left,right}; AudioBusBuffers bIn,bOut;
    bIn.numChannels=bOut.numChannels=2; bIn.channelBuffers64=bOut.channelBuffers64=channels;
    ProcessData d; d.symbolicSampleSize=kSample64; d.numSamples=4; d.numInputs=d.numOutputs=1;
    d.inputs=&bIn; d.outputs=&bOut; d.inputParameterChanges=&change; OK(h.dsp->process(d));
    CHECK(left[0]==right[0] && left[2]==right[2] && left[3]==.1234567891011 && right[3]==-.9876543210123);
}

#ifdef _WIN32
struct Handler final : IComponentHandler {
    MOCK_REFS
    int last=-1,begins=0,ends=0;
    tresult PLUGIN_API beginEdit(ParamID) override { ++begins; return kResultOk; }
    tresult PLUGIN_API performEdit(ParamID id,ParamValue) override { last=id; return kResultOk; }
    tresult PLUGIN_API endEdit(ParamID) override { ++ends; return kResultOk; }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
};
void gui(IPluginFactory* f) {
    Host h(f); Handler handler; OK(h.ctrl->setComponentHandler(&handler));
    auto* view=h.ctrl->createView("editor"); CHECK(view);
    HWND parent=CreateWindowA("STATIC","VST3 test host",WS_OVERLAPPEDWINDOW|WS_VISIBLE,0,0,740,550,nullptr,nullptr,GetModuleHandle(nullptr),nullptr); CHECK(parent);
    for(int t=0;t<2;++t) {
        OK(view->attached(parent,kPlatformTypeHWND));
        HWND w=GetWindow(parent,GW_CHILD); CHECK(w);
        for(int fx=0;fx<FX_COUNT;++fx) {
            SendMessage(GetDlgItem(w,100+fx),BM_CLICK,0,0);
            int id=layout().enable[fx]; auto before=h.ctrl->getParamNormalized(id);
            SendMessage(GetDlgItem(w,110+fx),BM_CLICK,0,0);
            CHECK(handler.last==id && h.ctrl->getParamNormalized(id)==1-before);
            auto bar=GetDlgItem(w,200); SendMessage(bar,TBM_SETPOS,TRUE,0);
            SendMessage(w,WM_HSCROLL,TB_THUMBPOSITION,reinterpret_cast<LPARAM>(bar));
            CHECK(handler.last==id+1 && h.ctrl->getParamNormalized(id+1)==0);
        }
        CHECK(handler.begins==handler.ends); OK(view->removed());
    }
    DestroyWindow(parent); view->release(); h.ctrl->setComponentHandler(nullptr);
}
#endif
int main(int argc,char** argv) {
    CHECK(argc==2);
#ifdef _WIN32
    auto module=LoadLibraryA(argv[1]); CHECK(module);
    auto get=reinterpret_cast<IPluginFactory*(PLUGIN_API*)()>(GetProcAddress(module,"GetPluginFactory"));
#else
    auto module=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL); if(!module) std::puts(dlerror()); CHECK(module);
    auto get=reinterpret_cast<IPluginFactory*(*)()>(dlsym(module,"GetPluginFactory"));
#endif
    CHECK(get); auto* f=get(); CHECK(f && f->countClasses()==2);
    compare(f,-1,false);
    for(int mask=0;mask<64;++mask) compare(f,mask,false);
    compare(f,63,true);
    std::puts("PASS 2,409,858 output frames: boot defaults, 64 switch combinations, edited settings and timed automation. Peak error 0.");
    recall(f); for(int r:{8000,22050,44100,48000,88200,96000,192000,384000}) rateCheck(f,r);
    for(int r:{44100,48000,96000,192000}) delayTiming(f,r); doubleBus(f);
    std::puts("PASS 300 ms wet delay arrival at 4 sample rates, in-place 64-bit bus and offset bypass.");
    std::puts("PASS state round trip, invalid state rejection, independent instances, mono/stereo routing, bypass, and latency at 8 sample rates.");
#ifdef _WIN32
    gui(f); std::puts("PASS Windows editor attach, switch and slider gestures, page selection, detach and reopen.");
#endif
    f->release();
}
