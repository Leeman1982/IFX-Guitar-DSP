// ZOMBI SS rehearsal rig: gate -> [NAM pre] -> screamer -> amp -> [NAM post] -> graphic EQ -> chorus -> delay.
// Output is an amp "line out" (pre-cabinet). Put a cabinet IR after it.
#pragma once
#include "Filters.hpp"
#include "Nam.hpp"
#include "Oversampler.hpp"
#include "../Params.hpp"
#include <vector>
#include <cstdlib>
#include <array>
#include <cstdint>

namespace zdsp {

// ---------------------------------------------------------------- helpers
inline float hermite(const float* buf, int mask, float pos) {
    // pos: fractional read index (already wrapped into buffer space)
    const int i = int(pos);
    const float f = pos - float(i);
    const float xm1 = buf[(i - 1) & mask], x0 = buf[i & mask], x1 = buf[(i + 1) & mask], x2 = buf[(i + 2) & mask];
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

struct DelayLine {
    std::vector<float> buf; int mask = 0, w = 0;
    void allocate(int minSamples) {
        int n = 1; while (n < minSamples + 4) n <<= 1;
        buf.assign(n, 0.0f); mask = n - 1; w = 0;
    }
    void reset() { std::fill(buf.begin(), buf.end(), 0.0f); w = 0; }
    inline void push(float x) { buf[w] = x; w = (w + 1) & mask; }
    // delay in samples (>= 1), measured from the most recently pushed sample
    inline float read(float d) const {
        float pos = float(w - 1) - d;
        pos += float(buf.size()) * (pos < 0.0f ? 1.0f : 0.0f);
        if (pos < 0.0f) pos += float(buf.size());
        return hermite(buf.data(), mask, pos);
    }
};

// Bypass crossfader shared by all pedals
struct Fade {
    Smooth s;
    void prepare(float fs) { s.setTime(4.0f, fs); }
    bool active() const { return s.y > 1e-4f || s.target > 0.0f; }
};

// ---------------------------------------------------------------- noise gate
// Decimator-style: detects on the clean DI, mutes after the amp, so the
// detector sees pick attack and the gate kills amp hiss between riffs.
struct Gate {
    // Mean-square detector (fast up, slower down) so hiss peaks don't hold it open.
    OnePole dcCut; float env = 0, gain = 0, att = 0, rel = 0, envUp = 0, envDn = 0, thrOpen = 0, thrClose = 0;
    int hold = 0, holdLen = 0;
    void prepare(float fs) {
        dcCut.set(70.0f, fs); att = 1.0f - std::exp(-1.0f / (0.0006f * fs));
        envUp = 1.0f - std::exp(-1.0f / (0.0004f * fs));
        envDn = 1.0f - std::exp(-1.0f / (0.010f * fs)); holdLen = int(0.030f * fs);
    }
    void set(float thrDb, float releaseMs, float fs) {
        thrOpen = dbToGain(2.0f * thrDb); thrClose = thrOpen * 0.25f;  // power domain, 6 dB hysteresis
        rel = std::exp(-6.9f / (0.001f * releaseMs * fs));             // -60 dB after `release`
    }
    void reset() { dcCut.reset(); env = 0; gain = 0; hold = 0; }
    inline float tick(float x) {
        const float h = dcCut.hp(x), p = h * h;
        env += (p > env ? envUp : envDn) * (p - env);
        if (env > thrOpen) hold = holdLen;
        else if (env < thrClose && hold > 0) --hold;
        const bool open = hold > 0;
        if (open) gain += att * (1.0f - gain); else gain *= rel;
        return gain;
    }
};

// ---------------------------------------------------------------- screamer (TS808-style)
struct Screamer {
    OnePole hp720, lpFb, toneLp, dc, sdLp1, sdLp2; float drive = 0, toneMix = 0; bool asym = false;
    Smooth level;
    // SD mode: extra 2-pole roll-off after the tone stage. Fitted to SD-1 captures, which have
    // 2-8 dB less energy above 6 kHz than the TS voicing at its darkest tone setting.
    static constexpr float kSdLpHz = 5000.0f;   // best single value over 9 SD-1 captures (4 kHz suits high drive, 6.5 kHz low drive)
    static float sdLpHz() {
#ifdef ZSS_FIT_ENV
        if (const char* e = std::getenv("ZSS_SD_LP")) return float(std::atof(e));
#endif
        return kSdLpHz;
    }
    void prepare(float fsO) {
        hp720.set(720.0f, fsO); toneLp.set(723.0f, fsO); dc.set(12.0f, fsO); level.setTime(20.0f, fsO);
        sdLp1.set(sdLpHz(), fsO); sdLp2.set(sdLpHz(), fsO);
    }
    void set(float driveKnob, float toneKnob, float levelKnob, bool asymClip, float fsO) {
        asym = asymClip;
        const float d = driveKnob * driveKnob;                 // audio-taper 500k pot
        const float rf = 51e3f + 500e3f * d;
        drive = rf / 4.7e3f;
        lpFb.set(1.0f / (2.0f * kPi * rf * 51e-12f), fsO);    // 51 pF across the feedback
        toneMix = 0.15f + 1.25f * toneKnob * toneKnob;
        level.target = 1.7f * levelKnob * levelKnob;          // ~ +4.6 dB at full
    }
    void reset() { hp720.reset(); lpFb.reset(); toneLp.reset(); dc.reset(); sdLp1.reset(); sdLp2.reset(); }
    static inline float diodes(float v) {                    // soft silicon pair, knee ~0.55 V
        const float u = v * (1.0f / 0.55f);
        return 0.55f * u / std::sqrt(std::sqrt(1.0f + u * u * u * u));
    }
    // SD-style: one diode in one direction, two in series in the other (knee 2x on that side).
    // Gives the even harmonics measured on SD-1 captures (H2 -18..-36 dBc) that the TS pair lacks.
    // Polarity chosen by comparison with the captures: the opposite sign matched the spectrum
    // but not the waveform (MR-STFT 3.8 vs 2.3 dB, ESR -11.4 vs -13.4 dB on Boost-I).
    static inline float diodesAsym(float v) { return v <= 0.0f ? diodes(v) : 2.0f * diodes(0.5f * v); }
    inline float tick(float x) {
        const float v = lpFb.lp(hp720.hp(x)) * drive;
        const float y = x + (asym ? diodesAsym(v) : diodes(v));
        const float lo = toneLp.lp(y);
        float t = lo + (y - lo) * toneMix;
        if (asym) t = sdLp2.lp(sdLp1.lp(t)); else { sdLp1.s = sdLp2.s = t; }   // kept warm: no click when switching
        return dc.hp(t) * level.next();
    }
};

// ---------------------------------------------------------------- amp (pre-cab)
struct Amp {
    // preamp
    OnePole inHp, inLp, s1Dc, s1Lp, tightHp, s2Dc, s2Lp, s3Dc, s3Lp;
    Svf bright, cathode;
    ToneStack stack;
    // power amp
    Svf presence, resonance, xfmrHp, loadHf;
    OnePole xfmrLp, sagLp;
    float sag = 0, sagAtt = 0, sagRel = 0;
    Smooth pre2, gain3, out;
    float fsO = 192000.0f;
    double lastT = -1, lastM = -1, lastB = -1;

    static inline float triode(float x, float bias, float tb, float norm) {
        return (fastTanh(x + bias) - tb) * norm;
    }
    void prepare(float fs) {
        fsO = fs;
        inHp.set(25.0f, fs); inLp.set(11000.0f, fs); s1Dc.set(12.0f, fs); s1Lp.set(9000.0f, fs);
        tightHp.set(55.0f, fs); cathode.lowShelf(200.0f, 0.6f, -3.0f, fs);
        s2Dc.set(18.0f, fs); s2Lp.set(6000.0f, fs);
        s3Dc.set(18.0f, fs); s3Lp.set(5200.0f, fs);
        resonance.bell(95.0f, 0.8f, 6.0f, fs);
        xfmrHp.highpass(38.0f, 0.65f, fs); xfmrLp.set(15000.0f, fs);
        loadHf.highShelf(2600.0f, 0.6f, 0.5f, fs);
        sagAtt = 1.0f - std::exp(-1.0f / (0.008f * fs));
        sagRel = 1.0f - std::exp(-1.0f / (0.150f * fs));
        sagLp.set(30.0f, fs);
        pre2.setTime(25.0f, fs); gain3.setTime(25.0f, fs); out.setTime(25.0f, fs);
        lastT = lastM = lastB = -1;
    }
    void set(float g, float bass, float mid, float treb, float pres, float vol) {
        pre2.target  = dbToGain(-24.0f + 56.0f * g * std::sqrt(g));   // clean -> crunch -> thrash
        gain3.target = dbToGain(6.0f + 14.0f * g);
        bright.highShelf(1800.0f, 0.6f, 2.5f * (1.0f - 0.6f * g), fsO);
        presence.highShelf(3300.0f, 0.55f, -4.0f + 11.0f * pres, fsO);
        // log-taper bass pot, linear mid / treble (as on the real amp)
        const double l = (std::exp(3.4 * bass) - 1.0) / (std::exp(3.4) - 1.0);
        const double m = 0.02 + 0.98 * mid, t = 0.02 + 0.98 * treb;
        if (std::fabs(t - lastT) > 1e-4 || std::fabs(m - lastM) > 1e-4 || std::fabs(l - lastB) > 1e-4) {
            stack.set(t, m, 0.005 + 0.995 * l, fsO); lastT = t; lastM = m; lastB = l;
        }
        out.target = dbToGain(-31.0f + 40.0f * vol);   // vol 5 -> about -16 dBFS RMS for a -9 dBFS-peak DI
    }
    void snap() { pre2.snap(pre2.target); gain3.snap(gain3.target); out.snap(out.target); }
    void reset() {
        for (OnePole* f : {&inHp, &inLp, &s1Dc, &s1Lp, &tightHp, &s2Dc, &s2Lp, &s3Dc, &s3Lp, &xfmrLp, &sagLp}) f->reset();
        for (Svf* f : {&bright, &cathode, &presence, &resonance, &xfmrHp, &loadHf}) f->reset();
        stack.reset(); sag = 0;
    }
    inline float tick(float x) {
        // V1a: first gain stage (input level of a hot humbucker ~0.3-0.5 V peak)
        float v = bright.run(inLp.lp(inHp.hp(x))) * 2.4f;
        v = triode(v, 0.25f, 0.244918662f, 1.0f / (1.0f - 0.244918662f * 0.244918662f));
        v = s1Lp.lp(s1Dc.hp(v));
        // V1b: gain knob sits here, partially bypassed cathode = tight lows
        v = cathode.run(tightHp.hp(v)) * pre2.next();
        v = triode(v, 0.35f, 0.336375544f, 1.0f / (1.0f - 0.336375544f * 0.336375544f));
        v = s2Lp.lp(s2Dc.hp(v));
        // V2a: cascaded stage (the "mod")
        v = triode(v * gain3.next(), 0.3f, 0.291312612f, 1.0f / (1.0f - 0.291312612f * 0.291312612f));
        v = s3Lp.lp(s3Dc.hp(v));
        // V2b: cathode follower squashes the positive half
        v = v > 0.0f ? v / (1.0f + 0.55f * v) : v;
        // passive TMB stack, then make-up and power amp
        v = stack.run(v) * 1.3f;
        // push-pull power stage with supply sag; presence/resonance model the
        // frequency-dependent negative feedback, so they act on the output
        const float drive = 1.6f / (1.0f + 0.7f * sag);
        float p = fastTanh(v * drive + 0.06f) - 0.059928155f;
        const float a = std::fabs(p);
        sag += (a > sag ? sagAtt : sagRel) * (a - sag);
        p = resonance.run(presence.run(p));
        p = xfmrLp.lp(xfmrHp.run(p));
        p = loadHf.run(p);
        return p * out.next();
    }
};

// ---------------------------------------------------------------- 10-band graphic EQ
struct GraphicEq {
    static constexpr float freqs[10] = {31.25f, 62.5f, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
    std::array<Svf, 10> band; std::array<float, 10> last{}; Smooth level; float fs = 48000;
    void prepare(float f) { fs = f; last.fill(999.0f); level.setTime(20.0f, f); }
    void set(const float* db, float levelDb) {
        for (int i = 0; i < 10; ++i) if (std::fabs(db[i] - last[i]) > 1e-3f) {
            const float fc = std::min(freqs[i], 0.45f * fs);
            band[i].bell(fc, 1.6f, db[i], fs); last[i] = db[i];
        }
        level.target = dbToGain(levelDb);
    }
    void reset() { for (auto& b : band) b.reset(); }
    inline float tick(float x) { for (auto& b : band) x = b.run(x); return x * level.next(); }
};

// ---------------------------------------------------------------- chorus (2 voice, BBD-ish)
struct Chorus {
    DelayLine line; OnePole wetLp, wetHp; double ph1 = 0, ph2 = 0.37; float fs = 48000;
    Smooth rate, depth, mix;
    void prepare(float f) {
        fs = f; line.allocate(int(0.04f * f)); wetLp.set(6500.0f, f); wetHp.set(110.0f, f);
        rate.setTime(50.0f, f); depth.setTime(50.0f, f); mix.setTime(20.0f, f);
    }
    void set(float hz, float d, float m) { rate.target = hz; depth.target = d; mix.target = m; }
    void reset() { line.reset(); wetLp.reset(); wetHp.reset(); }
    inline float tick(float x) {
        line.push(x);
        const float r = rate.next(), d = depth.next() * 0.0028f * fs, m = mix.next();
        ph1 += r / fs; ph2 += r * 1.31f / fs;
        if (ph1 >= 1.0) ph1 -= 1.0;
        if (ph2 >= 1.0) ph2 -= 1.0;
        const float l1 = 0.5f + 0.5f * std::sin(2.0f * kPi * float(ph1));
        const float l2 = 0.5f + 0.5f * std::sin(2.0f * kPi * float(ph2));
        const float w = 0.5f * (line.read(0.0062f * fs + d * l1) + line.read(0.0105f * fs + 0.8f * d * l2));
        const float wet = wetHp.hp(wetLp.lp(w));
        return x * (1.0f - 0.45f * m) + wet * m;
    }
};

// ---------------------------------------------------------------- delay (analog-voiced)
struct Delay {
    DelayLine line; OnePole fbLp, fbHp; Smooth time, fb, mix; double wow = 0; float fs = 48000;
    void prepare(float f) {
        fs = f; line.allocate(int(1.3f * f)); fbLp.set(3200.0f, f); fbHp.set(140.0f, f);
        time.setTime(180.0f, f); fb.setTime(30.0f, f); mix.setTime(20.0f, f);
    }
    void set(float ms, float feedback, float m) { time.target = ms * 0.001f * fs; fb.target = feedback; mix.target = m; }
    void snap() { time.snap(time.target); }
    void reset() { line.reset(); fbLp.reset(); fbHp.reset(); }
    inline float tick(float x) {
        wow += 0.45 / fs; if (wow >= 1.0) wow -= 1.0;
        const float d = std::max(4.0f, time.next() + 0.00012f * fs * std::sin(2.0f * kPi * float(wow)));
        const float y = line.read(d);
        const float rep = fbHp.hp(fbLp.lp(y));
        line.push(x + fastTanh(rep * fb.next() * 1.1f) * 0.91f);
        return x + y * mix.next();
    }
};

// ---------------------------------------------------------------- the whole rig
class Rig {
public:
    static constexpr int kMaxBlock = 32;
    void prepare(double hostRate) {
        fs = float(hostRate);
        os.prepare(hostRate);
        fsO = fs * float(os.factor);
        std::fill(std::begin(dryLine), std::end(dryLine), 0.0f); dryPos = 0;
        gate.prepare(fs); ts.prepare(fsO); amp.prepare(fsO); eq.prepare(fs); chorus.prepare(fs); delay.prepare(fs);
        for (Fade* f : {&fGate, &fTs, &fAmp, &fEq, &fCh, &fDl, &fNam}) f->prepare(fs);
        fTsO.prepare(fsO); fAmpO.prepare(fsO);
        inTrim.setTime(20.0f, fs); outLvl.setTime(20.0f, fs); byp.s.setTime(8.0f, fs);
        namIn.setTime(20.0f, fs); namOut.setTime(20.0f, fs); trans.setTime(2.5f, fs); trans.snap(1.0f); transHold = 0;
        namDly.allocate(2048);
        if (nam) nam->prepare(hostRate);
        if (namNext) namNext->prepare(hostRate);
        hostRate_ = hostRate;
        applyParams(true);
        reset();
    }
    void reset() {
        os.reset(); gate.reset(); ts.reset(); amp.reset(); eq.reset(); chorus.reset(); delay.reset();
        namDly.reset(); namRunning = false;
        if (nam) nam->prepare(hostRate_);   // resamplers + nets back to the prewarmed state (no allocation at the same rate)
    }
    // normalized values, one per ParamId
    std::array<float, zombi::ParamCount> values{};
    void setDefaults() { for (int i = 0; i < zombi::ParamCount; ++i) values[i] = float(zombi::params()[i].defNorm()); }

    void applyParams(bool snap = false) {
        using namespace zombi;
        auto P = [&](int id) { return float(params()[id].toPlain(values[id])); };
        auto K = [&](int id) { return values[id]; };  // knob 0..1
        gate.set(P(GateThresh), P(GateRelease), fs);
        ts.set(K(TsDrive), K(TsTone), K(TsLevel), P(TsClip) > 0.5f, fsO);
        amp.set(K(AmpGain), K(AmpBass), K(AmpMid), K(AmpTreble), K(AmpPresence), K(AmpVolume));
        float db[10]; for (int i = 0; i < 10; ++i) db[i] = P(Eq31 + i);
        eq.set(db, P(EqLevel));
        chorus.set(P(ChRate), K(ChDepth), K(ChMix));
        delay.set(P(DlTime), 0.92f * K(DlFeedback), K(DlMix) * 0.95f);
        inTrim.target = dbToGain(P(InputTrim));
        outLvl.target = P(OutputLevel) <= -29.9f ? 0.0f : dbToGain(P(OutputLevel));
        fGate.s.target = P(GateOn); fTs.s.target = fTsO.s.target = P(TsOn);
        fAmp.s.target = fAmpO.s.target = P(AmpOn); fEq.s.target = P(EqOn);
        fCh.s.target = P(ChOn); fDl.s.target = P(DlOn); byp.s.target = P(Bypass);
        fNam.s.target = P(NamOn); namIn.target = dbToGain(P(NamInput)); namOut.target = dbToGain(P(NamLevel));
        wantPost = P(NamPost) > 0.5f; wantLite = P(NamLite) > 0.5f;
        if (snap) {
            amp.snap(); delay.snap(); inTrim.snap(inTrim.target); outLvl.snap(outLvl.target);
            for (Fade* f : {&fGate, &fTs, &fAmp, &fEq, &fCh, &fDl, &fTsO, &fAmpO, &byp, &fNam}) f->s.snap(f->s.target);
            ts.level.snap(ts.level.target); eq.level.snap(eq.level.target);
            chorus.rate.snap(chorus.rate.target); chorus.depth.snap(chorus.depth.target); chorus.mix.snap(chorus.mix.target);
            delay.fb.snap(delay.fb.target); delay.mix.snap(delay.mix.target);
            namIn.snap(namIn.target); namOut.snap(namOut.target);
            post = wantPost; lite = wantLite;
        }
    }

    // ---- NAM slot (audio thread side). The caller builds packages off-thread.
    // offerNam: queue a package (nullptr = unload). The swap happens under a
    // short output mute; the previous package then appears in takeRetired().
    bool offerNam(nam::NamPackage* p) {
        if (namSwapWaiting) return false;
        namNext = p; namSwapWaiting = true; return true;
    }
    nam::NamPackage* takeRetired() { auto* r = namRetired; namRetired = nullptr; return r; }
    // immediate swap for offline use (render tool, tests); returns the old package
    nam::NamPackage* setNamNow(nam::NamPackage* p) {
        auto* old = nam; nam = p; if (nam) nam->prepare(hostRate_); namRunning = false; namDly.reset(); return old;
    }
    const nam::NamPackage* namPackage() const { return nam; }
    bool namBusy() const { return namSwapWaiting; }

    // Mono in -> mono out, n <= kMaxBlock. Params must be applied by caller.
    void process(const float* in, float* out, int n) {
        // structural changes (model swap, position, size) happen under a ~10 ms mute
        // After the switch the output stays muted for kTransHoldMs so the stages after the
        // switch point (amp filters, DC blockers, a restarted model) settle before it fades in.
        const bool want = namSwapWaiting || wantPost != post || wantLite != lite;
        if (want) {
            trans.target = 0.0f;
            if (trans.y < 1e-3f && !namRetired) {
                if (namSwapWaiting) { namRetired = nam; nam = namNext; namNext = nullptr; namSwapWaiting = false; namDly.reset(); namRunning = false; }
                if (lite != wantLite && nam) namRunning = false;     // restart from the prewarmed state
                post = wantPost; lite = wantLite;
                transHold = int(kTransHoldMs * 0.001f * fs) + 1;
            }
        } else if (transHold > 0) {
            transHold -= n;
            if (transHold <= 0) { transHold = 0; trans.target = 1.0f; }
        }
        float up[Oversampler::kMaxFactor], gainBuf[kMaxBlock], x[kMaxBlock], y[kMaxBlock], dryIn[kMaxBlock];
        const int F = os.factor;
        for (int i = 0; i < n; ++i) {
            const float dry = in[i];
            dryIn[i] = std::isfinite(dry) ? dry : 0.0f;
            x[i] = dryIn[i] * inTrim.next();
            // gate detector on the DI
            const float gw = fGate.s.next();
            const float gg = gate.tick(x[i]);
            gainBuf[i] = 1.0f + gw * (gg - 1.0f);
        }
        if (nam && !post) namStage(x, n);
        for (int i = 0; i < n; ++i) {
            // oversampled non-linear section
            os.up(x[i], up);
            for (int k = 0; k < F; ++k) {
                float v = up[k];
                const float wt = fTsO.s.next();
                if (wt > 1e-4f) v += wt * (ts.tick(v) - v);
                const float wa = fAmpO.s.next();
                if (wa > 1e-4f) v += wa * (amp.tick(v) - v);
                up[k] = v;
            }
            y[i] = os.down(up);
        }
        if (nam && post) namStage(y, n);
        const int lat = latencySamples();
        for (int i = 0; i < n; ++i) {
            float v = y[i] * gainBuf[i];
            { const float w = fEq.s.next(); if (w > 1e-4f) v += w * (eq.tick(v) - v); }
            { const float w = fCh.s.next(); if (w > 1e-4f) v += w * (chorus.tick(v) - v); }
            { const float w = fDl.s.next(); if (w > 1e-4f) v += w * (delay.tick(v) - v); else delay.tick(0.0f); }
            v *= outLvl.next() * trans.next();
            // bypass path is delayed by the reported latency so it stays sample-aligned
            dryLine[dryPos] = dryIn[i];
            const float dd = dryLine[(dryPos - lat) & kDryMask]; dryPos = (dryPos + 1) & kDryMask;
            // float smoothing stalls ~1e-5 short of 1.0 (k*(1-y) rounds away), which would leak
            // the wet signal at -100 dB into a "bypassed" output: snap the last step
            if (std::fabs(byp.s.target - byp.s.y) < 4e-5f) byp.s.y = byp.s.target;
            const float b = byp.s.next();
            out[i] = v + b * (dd - v);
        }
        // keep the meters cheap: track input peak for the UI clip LED
        for (int i = 0; i < n; ++i) { const float a = std::fabs(in[i]); if (a > inPeak) inPeak = a; }
    }
    float inPeak = 0;     // read & cleared by processor
    // measured low-frequency group delay of the IIR oversampler: 4.85 (8x), 4.43 (4x), 3.38 (2x) samples,
    // plus the NAM resamplers when a model is loaded and the host does not run at the model's rate
    int latencySamples() const { return osLatency() + (nam ? nam->runner.latency() : 0); }
    int osLatency() const { return os.factor >= 8 ? 5 : os.factor == 4 ? 4 : os.factor == 2 ? 3 : 0; }

private:
    static constexpr int kDryMask = 1023;
    float fs = 48000, fsO = 192000; double hostRate_ = 48000;
    Oversampler os;
    Gate gate; Screamer ts; Amp amp; GraphicEq eq; Chorus chorus; Delay delay;
    Fade fGate, fTs, fAmp, fEq, fCh, fDl, fTsO, fAmpO, byp, fNam;
    float dryLine[kDryMask + 1] = {}; int dryPos = 0;
    Smooth inTrim, outLvl, namIn, namOut, trans;
    // NAM slot state
    nam::NamPackage* nam = nullptr;
    nam::NamPackage* namNext = nullptr;
    nam::NamPackage* namRetired = nullptr;
    static constexpr float kTransHoldMs = 40.0f;
    int transHold = 0;
    bool namSwapWaiting = false, namRunning = false, post = true, wantPost = true, lite = false, wantLite = false;
    DelayLine namDly;   // keeps the latency constant while the slot is switched off

    // Runs the loaded model in place on buf (host rate). When the slot is off the
    // signal is only delayed by the resampler latency, so latency never changes.
    void namStage(float* buf, int n) {
        const int L = nam->runner.latency();
        const bool on = fNam.active();
        float wet[kMaxBlock];
        if (on) {
            auto& sub = nam->model.subs[size_t(nam->model.indexForSize(lite ? 0.0 : 1.0))];
            if (!namRunning) { nam->runner.reset(); sub.net->reset(); namRunning = true; }
            float in[kMaxBlock];
            for (int i = 0; i < n; ++i) in[i] = buf[i] * namIn.next();
            nam->runner.process(sub.net.get(), in, wet, n);
        } else {
            namRunning = false;
            for (int i = 0; i < n; ++i) { namIn.next(); wet[i] = 0.0f; }
        }
        const float norm = nam->normGain;
        for (int i = 0; i < n; ++i) {
            namDly.push(buf[i]);
            const float d = L > 0 ? namDly.read(float(L)) : buf[i];
            const float w = fNam.s.next(), g = namOut.next() * norm;
            buf[i] = d + w * (wet[i] * g - d);
        }
    }
};

} // namespace zdsp
