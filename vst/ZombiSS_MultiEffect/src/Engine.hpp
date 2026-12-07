#pragma once
#include "effect_chain.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace zombi {
constexpr int wetControls = TS_PARAM_COUNT + NG_PARAM_COUNT + OD_PARAM_COUNT +
                            EQ_PARAM_COUNT + CH_PARAM_COUNT + DL_PARAM_COUNT;
constexpr int master = wetControls + FX_COUNT, bypass = master + 1, count = bypass + 1;
using Settings = std::array<int32_t, count>; // Encoder positions, also used for session recall.
struct Control {
    char title[64]{};
    const char* label = "";
    const char* unit = "";
    int fx = -1, knob = -1, steps = 1, initial = 0;
    double low = 0, high = 1;
    float plain(int pos) const {
        return static_cast<float>(low + (high-low)*pos/steps);
    }
    int position(double normalized) const {
        return std::isfinite(normalized) ? static_cast<int>(std::lround(std::clamp(normalized,0.,1.)*steps)) : initial;
    }
};
struct Layout {
    std::array<Control,count> controls{};
    Settings defaults{};
    std::array<int,FX_COUNT> enable{};
    Layout() {
        EffectChain chain{};
        EffectChain_Init(&chain);
        int id = 0;
        for (int fx=0; fx<FX_COUNT; ++fx) {
            enable[fx] = id;
            auto& sw = controls[id++];
            sw.fx=fx; sw.label="Enabled"; sw.initial=chain.active[fx];
            std::snprintf(sw.title,sizeof sw.title,"%s On",chain.fxNames[fx]);
            for (int j=0; j<chain.paramCount[fx]; ++j) {
                auto& c=controls[id++]; const ParamDesc& p=chain.params[fx][j];
                c.fx=fx; c.knob=j; c.label=p.name; c.unit=p.unit;
                c.low=p.min; c.high=p.max; c.steps=std::lround((p.max-p.min)/p.step);
                c.initial=std::lround((p.value-p.min)/p.step);
                std::snprintf(c.title,sizeof c.title,"%s %s",chain.fxNames[fx],p.name);
            }
        }
        auto& volume=controls[master]; volume.label="Master volume"; volume.unit="%";
        volume.high=100; volume.steps=50; volume.initial=std::lround(chain.masterVolume*50);
        std::strcpy(volume.title,"Master Volume");
        controls[bypass].label="Bypass"; std::strcpy(controls[bypass].title,"Bypass");
        for (int i=0;i<count;++i) defaults[i]=controls[i].initial;
    }
};
inline const Layout& layout() { static const Layout data; return data; }

// A causal polyphase, Blackman-windowed sinc. Tables are prepared off the audio thread.
// The direct 48 kHz path never passes samples through this filter.
class Sinc {
    static constexpr int phases=512;
    int size=0, head=0;
    std::vector<float> history, table;
public:
    void prepare(double cutoff, double delay, int direction) {
        size=2*static_cast<int>(std::ceil(delay))+5; head=0;
        history.assign(2*size,0.f); table.resize((phases+1)*size);
        const double pi=std::acos(-1.);
        for(int p=0;p<=phases;++p) {
            const double center=delay+direction*double(p)/phases;
            double sum=0;
            for(int k=0;k<size;++k) {
                double x=k-center, r=x/(delay+1.);
                double win=std::abs(r)>=1 ? 0 : .42+.5*std::cos(pi*r)+.08*std::cos(2*pi*r);
                double val=(std::abs(x)<1e-12 ? cutoff : std::sin(pi*cutoff*x)/(pi*x))*win;
                table[p*size+k]=float(val); sum+=val;
            }
            for(int k=0;k<size;++k) table[p*size+k]/=float(sum);
        }
    }
    void reset() { head=0; std::fill(history.begin(),history.end(),0.f); }
    void push(float x) {
        if (--head<0) head=size-1;
        history[head]=history[head+size]=x;
    }
    float sample(double fraction) const {
        int phase=std::clamp(int(fraction*phases+.5),0,phases);
        const float* coef=table.data()+phase*size;
        float sum=0; for(int k=0;k<size;++k) sum+=coef[k]*history[head+k];
        return sum;
    }
};
class Engine {
    EffectChain chain{};
    Sinc inputFilter, outputFilter;
    double rate=48000, clock=0;
    float processPedal(float input) {
        // Virtual ADC: round to the nearest signed 24-bit PCM code.
        float limited=std::isfinite(input) ? std::clamp(input,-1.f,8388607.f/8388608.f) : 0.f;
        float adc=std::nearbyint(limited*8388608.f)/8388608.f;
        float signal=EffectChain_Process(&chain,adc);
        // Same truncation and DAC scaling as audio_process_callback.
        return float(static_cast<int32_t>(signal*8388607.f))/8388608.f;
    }
    void apply(int id, int pos) {
        const auto& c=layout().controls[id];
        if(id==master) EffectChain_SetMasterVolume(&chain,pos/50.f);
        else if(id==bypass) return;
        else if(c.knob<0) chain.active[c.fx]=pos!=0;
        else EffectChain_SetParam(&chain,c.fx,c.knob,c.plain(pos));
    }
public:
    Settings settings=layout().defaults;
    int latency=0;
    Engine() { reset(); }
    void reset() {
        EffectChain_Init(&chain);
        for(int id=0;id<count;++id)
            if(settings[id]!=layout().defaults[id]) apply(id,settings[id]);
        inputFilter.reset(); outputFilter.reset(); clock=0;
    }
    void set(int id,int pos) {
        if(settings[id]!=pos) { settings[id]=pos; apply(id,pos); }
    }
    void prepare(double hostRate) {
        rate=hostRate; latency=0;
        if(rate!=48000.) {
            double ratio=rate/48000.;
            int pre=int(std::ceil(32*std::max(1.,ratio)));
            double post=std::ceil(32*std::max(1.,1./ratio));
            latency=pre+int(std::ceil(post*ratio));
            post=(latency-pre)/ratio;
            inputFilter.prepare(.96*std::min(1.,1./ratio),pre,1);
            outputFilter.prepare(.96*std::min(1.,ratio),post,-1);
        }
        reset();
    }
    float tick(float input) {
        if(rate==48000.) return processPedal(input);
        inputFilter.push(std::isfinite(input)?input:0.f);
        while(clock>=0.) {
            outputFilter.push(processPedal(inputFilter.sample(clock/48000.)));
            clock-=rate;
        }
        float out=outputFilter.sample(1.+clock/rate);
        clock+=48000.;
        return out;
    }
};
} // namespace zombi
