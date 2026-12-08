// Parameter table for ZOMBI SS Multi-Effect 2.x.
// IDs are stable: never reorder, only append (new saved parameters go before
// InputPeak, which is a meter and is never saved).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace zombi {

enum ParamId : int {
    GateOn, GateThresh, GateRelease,
    TsOn, TsDrive, TsTone, TsLevel,
    AmpOn, AmpGain, AmpBass, AmpMid, AmpTreble, AmpPresence, AmpVolume,
    EqOn, Eq31, Eq63, Eq125, Eq250, Eq500, Eq1k, Eq2k, Eq4k, Eq8k, Eq16k, EqLevel,
    ChOn, ChRate, ChDepth, ChMix,
    DlOn, DlTime, DlFeedback, DlMix,
    InputTrim, OutputLevel, Bypass,
    NamOn, NamInput, NamLevel, NamPost, NamLite,   // 2.1: neural model slot
    TsClip,               // 2.1: Screamer clipping, 0 = symmetric (TS), 1 = asymmetric (SD)
    InputPeak,            // read-only meter sent from processor to editor (not saved)
    ParamCount,
    StateCount = InputPeak
};

enum class Map { Switch, Linear, Log, Knob };  // Knob: 0..10 dial, plain == normalized*10

struct ParamDef {
    const char* title;   // host-facing name
    const char* label;   // printed on the pedal
    const char* unit;
    Map map;
    double lo, hi, def;  // plain units; def is plain
    double toPlain(double n) const {
        n = std::clamp(n, 0.0, 1.0);
        switch (map) {
        case Map::Switch: return n >= 0.5 ? 1.0 : 0.0;
        case Map::Log:    return lo * std::pow(hi / lo, n);
        default:          return lo + (hi - lo) * n;
        }
    }
    double toNorm(double p) const {
        switch (map) {
        case Map::Switch: return p >= 0.5 ? 1.0 : 0.0;
        case Map::Log:    return std::clamp(std::log(std::max(p, lo) / lo) / std::log(hi / lo), 0.0, 1.0);
        default:          return std::clamp((p - lo) / (hi - lo), 0.0, 1.0);
        }
    }
    double defNorm() const { return toNorm(def); }
};

inline const std::array<ParamDef, ParamCount>& params() {
    static const std::array<ParamDef, ParamCount> t = {{
        {"Gate On",            "ON",        "",   Map::Switch, 0, 1, 1},
        {"Gate Threshold",     "THRESH",    "dB", Map::Linear, -90, -20, -58},
        {"Gate Release",       "DECAY",     "ms", Map::Log,    15, 600, 90},

        {"Screamer On",        "ON",        "",   Map::Switch, 0, 1, 1},
        {"Screamer Drive",     "DRIVE",     "",   Map::Knob,   0, 10, 1.0},
        {"Screamer Tone",      "TONE",      "",   Map::Knob,   0, 10, 6.0},
        {"Screamer Level",     "LEVEL",     "",   Map::Knob,   0, 10, 8.0},

        {"Amp On",             "ON",        "",   Map::Switch, 0, 1, 1},
        {"Amp Gain",           "GAIN",      "",   Map::Knob,   0, 10, 7.0},
        {"Amp Bass",           "BASS",      "",   Map::Knob,   0, 10, 6.5},
        {"Amp Middle",         "MID",       "",   Map::Knob,   0, 10, 5.0},
        {"Amp Treble",         "TREBLE",    "",   Map::Knob,   0, 10, 5.0},
        {"Amp Presence",       "PRES",      "",   Map::Knob,   0, 10, 4.5},
        {"Amp Volume",         "VOLUME",    "",   Map::Knob,   0, 10, 5.0},

        {"EQ On",              "ON",        "",   Map::Switch, 0, 1, 1},
        {"EQ 31 Hz",           "31",        "dB", Map::Linear, -12, 12, 3},
        {"EQ 62 Hz",           "62",        "dB", Map::Linear, -12, 12, 2.5},
        {"EQ 125 Hz",          "125",       "dB", Map::Linear, -12, 12, 1.5},
        {"EQ 250 Hz",          "250",       "dB", Map::Linear, -12, 12, -1},
        {"EQ 500 Hz",          "500",       "dB", Map::Linear, -12, 12, -2.5},
        {"EQ 1 kHz",           "1K",        "dB", Map::Linear, -12, 12, -3},
        {"EQ 2 kHz",           "2K",        "dB", Map::Linear, -12, 12, -2},
        {"EQ 4 kHz",           "4K",        "dB", Map::Linear, -12, 12, 0},
        {"EQ 8 kHz",           "8K",        "dB", Map::Linear, -12, 12, 1.5},
        {"EQ 16 kHz",          "16K",       "dB", Map::Linear, -12, 12, 0},
        {"EQ Level",           "LEVEL",     "dB", Map::Linear, -12, 12, 1},

        {"Chorus On",          "ON",        "",   Map::Switch, 0, 1, 0},
        {"Chorus Rate",        "RATE",      "Hz", Map::Log,    0.08, 6.0, 0.6},
        {"Chorus Depth",       "DEPTH",     "",   Map::Knob,   0, 10, 5.0},
        {"Chorus Mix",         "MIX",       "",   Map::Knob,   0, 10, 5.0},

        {"Delay On",           "ON",        "",   Map::Switch, 0, 1, 0},
        {"Delay Time",         "TIME",      "ms", Map::Log,    40, 1200, 380},
        {"Delay Feedback",     "REPEATS",   "",   Map::Knob,   0, 10, 3.5},
        {"Delay Mix",          "MIX",       "",   Map::Knob,   0, 10, 3.0},

        {"Input Trim",         "INPUT",     "dB", Map::Linear, -12, 12, 0},
        {"Output Level",       "OUTPUT",    "dB", Map::Linear, -30, 12, 0},
        {"Bypass",             "BYPASS",    "",   Map::Switch, 0, 1, 0},

        {"NAM On",             "ON",        "",   Map::Switch, 0, 1, 0},
        {"NAM Input",          "INPUT",     "dB", Map::Linear, -18, 18, 0},
        {"NAM Level",          "LEVEL",     "dB", Map::Linear, -24, 12, 0},
        {"NAM Position",       "POST",      "",   Map::Switch, 0, 1, 1},   // 0: before drive + amp, 1: after amp
        {"NAM Lite",           "LITE",      "",   Map::Switch, 0, 1, 0},   // smaller sub-model of A2 files
        {"Screamer Clip",      "CLIP",      "",   Map::Switch, 0, 1, 0},   // 0: TS (symmetric), 1: SD (asymmetric)
        {"Input Peak",         "PEAK",      "",   Map::Linear, 0, 1, 0},
    }};
    return t;
}

inline const char* switchText(int id, bool on) {
    if (id == NamPost) return on ? "Post-amp" : "Pre-amp";
    if (id == NamLite) return on ? "Lite" : "Full";
    if (id == TsClip) return on ? "SD" : "TS";
    return on ? "On" : "Off";
}

inline void formatValue(int id, double norm, char* dst, size_t cap, bool unit = true) {
    const ParamDef& p = params()[id];
    double v = p.toPlain(norm);
    if (p.map == Map::Switch) { std::snprintf(dst, cap, "%s", switchText(id, v > 0.5)); return; }
    const char* u = unit && *p.unit ? p.unit : "";
    const char* sp = *u ? " " : "";
    if (p.map == Map::Knob)                std::snprintf(dst, cap, "%.1f", v);
    else if (!std::strcmp(p.unit, "dB"))   std::snprintf(dst, cap, "%+.1f%s%s", v, sp, u);
    else if (!std::strcmp(p.unit, "Hz"))   std::snprintf(dst, cap, "%.2f%s%s", v, sp, u);
    else                                   std::snprintf(dst, cap, "%.0f%s%s", v, sp, u);
}

} // namespace zombi
