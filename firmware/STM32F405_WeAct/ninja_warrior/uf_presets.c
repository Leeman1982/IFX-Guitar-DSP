#include "ultimate.h"
/* Factory presets.  Levels are matched in tools/ninja_warrior/test.py. */
#define OFF 0
#define ON  1
#define GATE(on, thr, rel)                            [P_GATE_ON] = on, [P_GATE_THR] = thr, [P_GATE_REL] = rel
#define COMP(on, type, amt, lvl)                      [P_CMP_ON] = on, [P_CMP_TYPE] = type, [P_CMP_AMT] = amt, [P_CMP_LVL] = lvl
#define DRIVE(on, type, gain, tone, lvl)              [P_DRV_ON] = on, [P_DRV_TYPE] = type, [P_DRV_GAIN] = gain, [P_DRV_TONE] = tone, [P_DRV_LVL] = lvl
#define AMP(on, type, gain, b, m, t, pres, mast, lvl) [P_AMP_ON] = on, [P_AMP_TYPE] = type, [P_GAIN] = gain, [P_BASS] = b, [P_MID] = m, \
                                                      [P_TREBLE] = t, [P_PRESENCE] = pres, [P_MASTER] = mast, [P_AMP_LVL] = lvl
#define CAB(on, type, lo, hi)                         [P_CAB_ON] = on, [P_CAB_TYPE] = type, [P_CAB_LOCUT] = lo, [P_CAB_HICUT] = hi
#define MOD(on, type, rate, depth, mix)               [P_MOD_ON] = on, [P_MOD_TYPE] = type, [P_MOD_RATE] = rate, [P_MOD_DEPTH] = depth, [P_MOD_MIX] = mix
#define DELAY(on, type, ms, note, fb, mod, mix)       [P_DLY_ON] = on, [P_DLY_TYPE] = type, [P_DLY_MS] = ms, [P_DLY_NOTE] = note, [P_DLY_FB] = fb, \
                                                      [P_DLY_MOD] = mod, [P_DLY_MIX] = mix
#define VERB(on, type, decay, tone, pre, mix)         [P_REV_ON] = on, [P_REV_TYPE] = type, [P_REV_DECAY] = decay, [P_REV_TONE] = tone, [P_REV_PRE] = pre, [P_REV_MIX] = mix
/* numbers of the guitar side's types (UF_DRIVE_NAME, UF_AMP_NAME, UF_CAB_NAME) */
enum { TS808, KLON, RAT, DS1, MUFF, FUZZFACE, TREBLE, CLEAN };
enum { TWEED_BASS, BLACK_TWIN, AC30, PLEXI, JCM800, SLO, RECTO, E5150, MARK2C, TWEED_DLX, JTM45, HIWATT };
enum { V30, GREEN, W75, BLUE2, US2, TWEED4, TWEED1, DARK };

const uf_preset UF_PRESET[UF_PRESETS] = {
    { "GLASS 84", {
        GATE(OFF, 60, 100), COMP(ON, CL_DYNACOMP, 112, 72), DRIVE(OFF, KLON, 40, 100, 100),
        AMP(ON, BLACK_TWIN, 92, 92, 140, 60, 0, 100, 124), CAB(ON, US2, 40, 152),
        MOD(ON, UF_CE2, 32, 120, 100), DELAY(ON, UF_DD2, 380, 0, 52, 0, 36), VERB(ON, UF_PLATE, 18, 132, 20, 52) } },
    { "LA SESSION", {
        GATE(OFF, 60, 100), COMP(ON, CL_DBX160, 120, 52), DRIVE(OFF, KLON, 40, 100, 100),
        AMP(ON, BLACK_TWIN, 84, 92, 140, 64, 0, 100, 132), CAB(ON, US2, 40, 172),
        MOD(ON, UF_TRISTEREO, 100, 100, 100), DELAY(ON, UF_DUAL, 480, 0, 60, 40, 52), VERB(ON, UF_HALL, 24, 132, 30, 52) } },
    { "CHIME AC", {
        GATE(OFF, 60, 100), COMP(OFF, CL_1176, 80, 100), DRIVE(OFF, TREBLE, 80, 100, 100),
        AMP(ON, AC30, 132, 92, 100, 68, 0, 120, 120), CAB(ON, BLUE2, 40, 168),
        MOD(OFF, UF_CE1, 48, 100, 100), DELAY(ON, UF_SDE3000, 375, 1, 76, 40, 60), VERB(ON, UF_PLATE, 20, 120, 20, 36) } },
    { "TWEED EDGE", {
        GATE(OFF, 60, 100), COMP(OFF, CL_1176, 80, 100), DRIVE(OFF, KLON, 40, 100, 100),
        AMP(ON, TWEED_DLX, 112, 92, 100, 112, 100, 112, 88), CAB(ON, TWEED1, 40, 200),
        MOD(ON, UF_OPTO, 84, 100, 200), DELAY(OFF, UF_TAPE, 130, 2, 32, 60, 52), VERB(ON, UF_SPRING, 25, 132, 0, 52) } },
    { "PLEXI ROCK", {
        GATE(OFF, 72, 100), COMP(OFF, CL_1176, 80, 100), DRIVE(OFF, TREBLE, 60, 100, 100),
        AMP(ON, PLEXI, 160, 92, 120, 64, 40, 152, 84), CAB(ON, GREEN, 60, 140),
        MOD(ON, UF_PHASE90, 48, 200, 80), DELAY(ON, UF_TAPE, 110, 2, 24, 52, 40), VERB(ON, UF_ROOM, 7, 112, 0, 36) } },
    { "BRIT 800", {
        GATE(ON, 92, 60), COMP(OFF, CL_1176, 80, 100), DRIVE(ON, TS808, 40, 112, 132),
        AMP(ON, JCM800, 140, 92, 132, 84, 60, 112, 116), CAB(ON, GREEN, 72, 160),
        MOD(OFF, UF_CE2, 32, 120, 100), DELAY(OFF, UF_DD2, 400, 0, 40, 0, 32), VERB(ON, UF_ROOM, 6, 112, 0, 32) } },
    { "RECTO METAL", {
        GATE(ON, 120, 32), COMP(OFF, CL_1176, 80, 100), DRIVE(ON, TS808, 0, 120, 160),
        AMP(ON, RECTO, 132, 112, 92, 80, 40, 100, 108), CAB(ON, V30, 92, 132),
        MOD(OFF, UF_FLANGER, 48, 160, 100), DELAY(OFF, UF_DD2, 400, 0, 40, 0, 32), VERB(OFF, UF_ROOM, 5, 112, 0, 24) } },
    { "5150 TIGHT", {
        GATE(ON, 124, 24), COMP(OFF, CL_1176, 80, 100), DRIVE(ON, TS808, 0, 132, 172),
        AMP(ON, E5150, 120, 100, 92, 80, 40, 100, 100), CAB(ON, V30, 100, 132),
        MOD(OFF, UF_FLANGER, 48, 160, 100), DELAY(OFF, UF_DD2, 400, 0, 40, 0, 32), VERB(OFF, UF_ROOM, 5, 112, 0, 24) } },
    { "SINGING SLO", {
        GATE(ON, 80, 120), COMP(OFF, CL_1176, 80, 100), DRIVE(ON, KLON, 60, 100, 132),
        AMP(ON, SLO, 132, 100, 132, 112, 92, 112, 108), CAB(ON, V30, 60, 172),
        MOD(OFF, UF_CE2, 32, 120, 100), DELAY(ON, UF_TAPE, 420, 0, 72, 52, 72), VERB(ON, UF_PLATE, 22, 112, 20, 44) } },
    { "MUFF LEAD", {
        GATE(ON, 72, 120), COMP(OFF, CL_DYNACOMP, 80, 100), DRIVE(ON, MUFF, 132, 92, 92),
        AMP(ON, HIWATT, 52, 92, 112, 100, 80, 100, 188), CAB(ON, GREEN, 52, 172),
        MOD(ON, UF_FLANGER, 32, 100, 52), DELAY(ON, UF_DM2, 440, 0, 76, 40, 72), VERB(ON, UF_HALL, 26, 112, 20, 44) } },
    { "VIBE FUZZ", {
        GATE(OFF, 72, 120), COMP(OFF, CL_DYNACOMP, 80, 100), DRIVE(ON, FUZZFACE, 132, 100, 92),
        AMP(ON, JTM45, 92, 92, 112, 112, 92, 112, 104), CAB(ON, GREEN, 52, 180),
        MOD(ON, UF_UNIVIBE, 68, 160, 100), DELAY(ON, UF_TAPE, 360, 0, 40, 72, 40), VERB(ON, UF_SPRING, 24, 120, 0, 36) } },
    { "FUNK SNAP", {
        GATE(OFF, 60, 100), COMP(ON, CL_DYNACOMP, 152, 76), DRIVE(OFF, CLEAN, 60, 100, 100),
        AMP(ON, BLACK_TWIN, 100, 80, 160, 40, 0, 92, 136), CAB(ON, US2, 60, 140),
        MOD(ON, UF_SMALLSTONE, 80, 160, 92), DELAY(OFF, UF_DD2, 120, 2, 20, 0, 32), VERB(ON, UF_ROOM, 5, 140, 0, 36) } },
    { "ROTARY SOUL", {
        GATE(OFF, 60, 100), COMP(ON, CL_1176, 80, 92), DRIVE(OFF, KLON, 60, 100, 100),
        AMP(ON, TWEED_BASS, 92, 100, 112, 100, 92, 112, 76), CAB(ON, TWEED4, 40, 192),
        MOD(ON, UF_ROTARY, 180, 160, 200), DELAY(OFF, UF_DD2, 300, 0, 40, 0, 32), VERB(ON, UF_SPRING, 28, 120, 0, 44) } },
    { "AMBIENT PAD", {
        GATE(OFF, 60, 100), COMP(ON, CL_DBX160, 132, 56), DRIVE(OFF, KLON, 40, 100, 100),
        AMP(ON, BLACK_TWIN, 80, 92, 140, 44, 0, 92, 132), CAB(ON, US2, 60, 120),
        MOD(ON, UF_DIMD, 100, 100, 100), DELAY(ON, UF_REVERSE, 500, 0, 92, 160, 92), VERB(ON, UF_SHIMMER, 60, 120, 40, 112) } },
    { "BASS SOLID", {
        GATE(OFF, 60, 100), COMP(ON, CL_DBX160, 132, 60), DRIVE(OFF, CLEAN, 40, 100, 100),
        AMP(ON, TWEED_BASS, 60, 120, 140, 40, 0, 92, 196), CAB(ON, DARK, 20, 80),
        MOD(OFF, UF_CE2, 24, 80, 72), DELAY(OFF, UF_DD2, 400, 0, 40, 0, 32), VERB(OFF, UF_ROOM, 5, 100, 0, 24) } },
    { "FLAT DI", {
        GATE(OFF, 60, 100), COMP(OFF, CL_1176, 80, 100), DRIVE(OFF, CLEAN, 40, 100, 100),
        AMP(OFF, BLACK_TWIN, 52, 100, 100, 100, 100, 100, 100), CAB(OFF, US2, 0, 200),
        MOD(OFF, UF_CE2, 32, 120, 100), DELAY(OFF, UF_DD2, 400, 0, 52, 0, 40), VERB(OFF, UF_PLATE, 18, 120, 20, 40) } },
};
