/*
 * Ninja Warrior: gate, comp, drive, amp, cabinet, modulation, delay, reverb and tuner.
 * WeAct STM32F405RGT6 + PCM1808 (mono in) + PCM5102 (stereo out).
 *
 *   DMA interrupt:  UF_Process (ultimate.c)
 *   main loop:      OLED, encoder, buttons, tap tempo, tuner, saving settings
 *
 * Works with nothing but the audio modules: the on-board KEY steps through the
 * presets (hold = bypass).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "Arduino.h"
#include "ifx_board_config.h"
#include "sh1106_oled.h"
extern "C" {
#include "audio_i2s.h"
}
#include "settings.h"
#include "splash.h"

static_assert(sizeof(uf_globals) % 4 == 0 && sizeof(uf_slot) % 4 == 0, "settings size");

static UltimateFactory g_uf;                                     /* CCM: fastest */
__attribute__((section(".sram"))) static uf_echo g_echo;
__attribute__((section(".sram"))) static uf_verb g_verb;
__attribute__((section(".sram"))) static uf_cab g_cab;
static SH1106 g_oled;
static uf_settings g_set;
static bool g_bypass, g_dirty;
static uint16_t g_dirtySlots;          /* presets to save, one bit each */
static uint32_t g_changedAt;

/* ---- audio ---------------------------------------------------------------- */
#define BLOCK_CYCLES ((float)AUDIO_FRAMES * 168.0e6f / 47991.07f)
static volatile uint32_t g_cycles;     /* slowly falling peak, per block */
static void audio_cb(const float *in, float *left, float *right, int n) {
    uint32_t t0 = board_cycles();
    UF_Process(&g_uf, in, left, right, n);
    uint32_t c = board_cycles() - t0, p = g_cycles;
    g_cycles = c > p ? c : p - (p >> 9);
    UF_ReportLoad(&g_uf, (float)c * (1.0f / BLOCK_CYCLES));
}
static unsigned cpu_pct(void) { return (unsigned)((float)g_cycles * (100.0f / BLOCK_CYCLES)); }

/* ---- settings <-> engine -------------------------------------------------- */
enum { LEVEL_0DB = 40, LEVEL_MAX = 46, INPUT_0DB = 12, INPUT_MAX = 24 };
static uint16_t *par(void) { return g_set.p[g_set.g.preset].p; }
static void defaults(void) {
    memset(&g_set, 0, sizeof g_set);
    g_set.g.level = LEVEL_0DB; g_set.g.input = INPUT_0DB;
    for (int i = 0; i < UF_PRESETS; i++) memcpy(g_set.p[i].p, UF_PRESET[i].p, sizeof UF_PRESET[i].p);
}
static void sanitize(void) {           /* UF_Set clamps the parameters */
    uf_globals &g = g_set.g;
    if (g.preset >= UF_PRESETS) g.preset = 0;
    if (g.out >= UF_OUTS) g.out = UF_OUT_STEREO;
    if (g.level > LEVEL_MAX) g.level = LEVEL_0DB;
    if (g.input > INPUT_MAX) g.input = INPUT_0DB;
    g.hold = g.hold != 0;
}
/* One record for the globals and one per preset, so that an edit writes 100 bytes, not all of them */
static void save_settings(void) {
    flash_log_save(SET_MAGIC, &g_set.g, sizeof g_set.g / 4u);
    for (uint32_t i = 0; i < UF_PRESETS; i++) if (g_dirtySlots >> i & 1u) flash_log_save(SET_MAGIC + 1u + i, &g_set.p[i], sizeof g_set.p[i] / 4u);
    g_dirtySlots = 0; g_dirty = false;
}
static void load_settings(void) {
    defaults();
    flash_log_load(SET_MAGIC, &g_set.g, sizeof g_set.g / 4u);
    for (uint32_t i = 0; i < UF_PRESETS; i++) flash_log_load(SET_MAGIC + 1u + i, &g_set.p[i], sizeof g_set.p[i] / 4u);
    sanitize();
    if (flash_log_full(8u * RECORDS)) {           /* before audio starts: takes 1-2 s */
        flash_log_erase();
        g_dirtySlots = 0xFFFF; save_settings();
    }
}
static void changed(void) { g_dirty = true; g_changedAt = millis(); }
static void edited(void) { g_dirtySlots |= (uint16_t)(1u << g_set.g.preset); changed(); }
static void set(int id, int v) { UF_Set(&g_uf, id, v); par()[id] = g_uf.p[id]; edited(); }
static void push_globals(void) {
    UF_SetOut(&g_uf, g_set.g.out);
    UF_SetLevelDb(&g_uf, (float)g_set.g.level - (float)LEVEL_0DB);
    UF_SetInputDb(&g_uf, (float)g_set.g.input - (float)INPUT_0DB);
}
static void load_preset(void) { UF_Load(&g_uf, par()); memcpy(par(), g_uf.p, sizeof g_uf.p); }
static int wrap(int v, int n) { return ((v % n) + n) % n; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void step_preset(int d) { g_set.g.preset = (uint16_t)wrap(g_set.g.preset + d, UF_PRESETS); load_preset(); changed(); }
static void factory_preset(void) { memcpy(par(), UF_PRESET[g_set.g.preset].p, sizeof g_set.p[0].p); load_preset(); edited(); }
static void toggle_bypass(void) { g_bypass = !g_bypass; UF_SetBypass(&g_uf, g_bypass); }

/* ---- tap tempo -------------------------------------------------------------- */
static const float NOTE[3] = { 1.0f, 0.75f, 0.5f };
static float g_beat;                   /* ms per quarter note, 0 = not tapped yet */
static void tempo_to_delay(void) {
    float ms = g_beat * NOTE[par()[P_DLY_NOTE]];
    while (ms > UF_EchoMaxMs(par()[P_DLY_TYPE])) ms *= 0.5f;   /* too slow for the memory: halve it */
    set(P_DLY_MS, (int)(ms + 0.5f));
}
static bool tap(uint32_t now) {        /* average of the taps of one run */
    static uint32_t first, last; static int count;
    const uint32_t gap = now - last;
    if (count == 0 || gap > 2000 || (count > 1 && (float)gap > 1.6f * g_beat)) { first = now; count = 0; }
    last = now;
    if (++count < 2) return false;
    g_beat = (float)(now - first) / (float)(count - 1);
    tempo_to_delay();
    return true;
}

/* ---- encoder and buttons --------------------------------------------------- */
static volatile int32_t s_detents;
static volatile uint32_t s_encT;       /* time of the last edge */
static volatile uint8_t s_encAB = 3;
static volatile bool s_encHalf;        /* this encoder moves half a cycle per click */
static void enc_isr(void) {
    static const int8_t T[16] = { 0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0 };
    static int8_t acc;
    uint8_t ab = (uint8_t)((digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B));
    acc = (int8_t)(acc + T[(s_encAB << 2) | ab]);
    s_encAB = ab; s_encT = millis();
    if (ab == 3 || (ab == 0 && s_encHalf)) {        /* resting position: a detent, whatever bounced */
        if (acc >= 2) s_detents++; else if (acc <= -2) s_detents--;
        acc = 0;
    }
}
/* Most encoders rest with both contacts open.  Some rest open, closed, open...: one that settles
 * at both, twice, is of that kind.  (One that always rests closed needs no special care.) */
static void enc_learn(uint32_t now) {
    static uint8_t rest = 1, flips;
    const uint8_t ab = s_encAB;
    if (s_encHalf || (ab != 0 && ab != 3) || (int32_t)(now - s_encT) < 250 || ab == rest) return;
    if (rest != 1 && ++flips >= 2) s_encHalf = true;
    rest = ab;
}
struct Button {
    uint8_t pin; bool down, fired; uint32_t t;
    void begin(void) { if (pin != BOARD_KEY_PIN) pinMode(pin, INPUT_PULLUP); }      /* KEY: set up by board_init */
    /* 0 nothing, 1 tap (on release), 2 held 600 ms, 3 just pressed */
    int poll(uint32_t now) {
        bool d = pin == BOARD_KEY_PIN ? board_key() : digitalRead(pin) == LOW;
        if (d != down && now - t > 25) { down = d; t = now; if (d) { fired = false; return 3; } if (!fired) return 1; }
        if (down && !fired && now - t > 600) { fired = true; return 2; }
        return 0;
    }
};
static Button b_key = { BOARD_KEY_PIN, false, false, 0 }, b_push = { PIN_ENC_PUSH, false, false, 0 },
              b_foot = { PIN_FOOT, false, false, 0 }, b_tap = { PIN_TAP, false, false, 0 },
              b_ok = { PIN_CONFIRM, false, false, 0 }, b_back = { PIN_BACK, false, false, 0 };

/* ---- menu --------------------------------------------------------------------
 * Main page: preset, the sections in signal order, output, tuner.  Push opens a section,
 * hold switches it on or off.  Inside: push a line to edit it, push again when done. */
enum { PG_MAIN, PG_GATE, PG_COMP, PG_DRIVE, PG_AMP, PG_CAB, PG_MOD, PG_DELAY, PG_REVERB, PG_OUT, PG_TUNER, PAGES };
enum { G_OUT = P_COUNT, G_LEVEL, G_INPUT, G_HOLD, G_BACK };
struct Item { const char *name; uint8_t id; };
static const Item GATE[] = { { "Level", P_GATE_THR }, { "Release", P_GATE_REL } },
    COMP[] = { { "Type", P_CMP_TYPE }, { "Sustain", P_CMP_AMT }, { "Level", P_CMP_LVL } },
    DRIVE[] = { { "Type", P_DRV_TYPE }, { "Drive", P_DRV_GAIN }, { "Tone", P_DRV_TONE }, { "Level", P_DRV_LVL } },
    AMP[] = { { "Amp", P_AMP_TYPE }, { "Gain", P_GAIN }, { "Bass", P_BASS }, { "Middle", P_MID }, { "Treble", P_TREBLE },
              { "Presence", P_PRESENCE }, { "Master", P_MASTER }, { "Volume", P_AMP_LVL } },
    CAB[] = { { "Cabinet", P_CAB_TYPE }, { "Low cut", P_CAB_LOCUT }, { "High cut", P_CAB_HICUT } },
    MOD[] = { { "Type", P_MOD_TYPE }, { "Rate", P_MOD_RATE }, { "Depth", P_MOD_DEPTH }, { "Effect", P_MOD_MIX } },
    DELAY[] = { { "Type", P_DLY_TYPE }, { "Time", P_DLY_MS }, { "Tap note", P_DLY_NOTE }, { "Repeats", P_DLY_FB }, { "Mod", P_DLY_MOD }, { "Mix", P_DLY_MIX } },
    REVERB[] = { { "Type", P_REV_TYPE }, { "Decay", P_REV_DECAY }, { "Tone", P_REV_TONE }, { "PreDelay", P_REV_PRE }, { "Mix", P_REV_MIX } },
    OUTPUTS[] = { { "Out", G_OUT }, { "Level", G_LEVEL }, { "Input", G_INPUT }, { "Hold TAP", G_HOLD } };
#define PAGE_OF(a) a, sizeof a / sizeof a[0]
static const struct { const char *name; const Item *it; uint8_t n; int8_t on; uint8_t show; } PAGE[PAGES] = {
    { "PRESET", nullptr, PAGES, -1, 0 }, { "GATE", PAGE_OF(GATE), P_GATE_ON, P_GATE_THR }, { "COMP", PAGE_OF(COMP), P_CMP_ON, P_CMP_TYPE },
    { "DRIVE", PAGE_OF(DRIVE), P_DRV_ON, P_DRV_TYPE }, { "AMP", PAGE_OF(AMP), P_AMP_ON, P_AMP_TYPE }, { "CAB", PAGE_OF(CAB), P_CAB_ON, P_CAB_TYPE },
    { "MOD", PAGE_OF(MOD), P_MOD_ON, P_MOD_TYPE }, { "DELAY", PAGE_OF(DELAY), P_DLY_ON, P_DLY_TYPE }, { "REVERB", PAGE_OF(REVERB), P_REV_ON, P_REV_TYPE },
    { "OUTPUT", PAGE_OF(OUTPUTS), -1, G_OUT }, { "TUNER", nullptr, 0, -1, G_BACK } };
static int s_page, s_line, s_top;
static bool s_edit, s_tuner;
static uint32_t s_clipAt;              /* last time the input was at full scale, 0 = never */
static uf_settings s_undo;             /* the settings when this edit began: BACK restores them */
static int lines(void) { return s_page == PG_MAIN ? (int)PAGES : PAGE[s_page].n + 1; }       /* +1: Back */
static int item_id(void) { return s_line < PAGE[s_page].n ? PAGE[s_page].it[s_line].id : (int)G_BACK; }
static bool is_list(int id) {
    return id == P_CMP_TYPE || id == P_DRV_TYPE || id == P_AMP_TYPE || id == P_CAB_TYPE || id == P_MOD_TYPE || id == P_DLY_TYPE || id == P_DLY_NOTE || id == P_REV_TYPE;
}
static void value_text(int id, char *v, size_t n) {
    static const char *const NOTES[3] = { "1/4", "1/8 DOT", "1/8" }, *const OUTS[UF_OUTS] = { "STEREO", "MONO", "L CAB R AMP", "ST NO CAB" };
    const uint16_t *p = par();
    switch (id) {
    case P_GATE_THR:  snprintf(v, n, "%.0fdB", (double)UF_GateDb(p[id])); break;
    case P_CMP_TYPE:  snprintf(v, n, "%s", UF_CompName(p[id])); break;
    case P_CAB_LOCUT: case P_CAB_HICUT: { const float f = UF_CutHz(id, p[id]); if (f > 0.0f) snprintf(v, n, "%dHz", (int)f); else strcpy(v, "off"); break; }
    case P_REV_PRE:   snprintf(v, n, "%dms", p[id]); break;
    case P_DRV_TYPE:  snprintf(v, n, "%s", UF_DriveName(p[id])); break;
    case P_AMP_TYPE:  snprintf(v, n, "%s", UF_AmpName(p[id])); break;
    case P_CAB_TYPE:  snprintf(v, n, "%s", UF_CabName(p[id])); break;
    case P_MOD_TYPE:  snprintf(v, n, "%s", UF_ModName(p[id])); break;
    case P_DLY_TYPE:  snprintf(v, n, "%s", UF_EchoName(p[id])); break;
    case P_REV_TYPE:  snprintf(v, n, "%s", UF_VerbName(p[id])); break;
    case P_MOD_RATE:  snprintf(v, n, "%.2fHz", (double)UF_ModRateHz(p[P_MOD_TYPE], p[id])); break;
    case P_DLY_MS:    snprintf(v, n, "%dms", clampi(p[id], 0, (int)UF_EchoMaxMs(p[P_DLY_TYPE]))); break;
    case P_DLY_NOTE:  snprintf(v, n, "%s", NOTES[p[id]]); break;
    case P_REV_DECAY: snprintf(v, n, "%.1fs", (double)p[id] * 0.1); break;
    case P_REV_TONE:  snprintf(v, n, "%.1fkHz", (double)UF_ToneHz(p[id]) * 0.001); break;
    case P_MID: {                                          /* these two have no middle control */
        const char *const a = UF_AmpName(p[P_AMP_TYPE]);
        if (!strcmp(a, "AC30 TB") || !strcmp(a, "TWEED DLX")) strcpy(v, "none"); else snprintf(v, n, "%.1f", (double)p[id] / 20.0);
        break; }
    case G_OUT:       snprintf(v, n, "%s", OUTS[g_set.g.out]); break;
    case G_LEVEL:     snprintf(v, n, "%ddB", g_set.g.level - LEVEL_0DB); break;
    case G_INPUT:     snprintf(v, n, "%+ddB", g_set.g.input - INPUT_0DB); break;
    case G_HOLD:      strcpy(v, g_set.g.hold ? "FREEZE" : "TUNER"); break;
    case G_BACK:      v[0] = 0; break;
    default:          snprintf(v, n, "%.1f", (double)p[id] / 20.0); break;
    }
}
static void line_text(int i, char *a, char *v, size_t n) {
    if (s_page != PG_MAIN) {
        const bool back = i >= PAGE[s_page].n;
        strcpy(a, back ? "< Back" : PAGE[s_page].it[i].name);
        value_text(back ? (int)G_BACK : PAGE[s_page].it[i].id, v, n);
        return;
    }
    strcpy(a, PAGE[i].name);
    if (i == PG_MAIN) snprintf(v, n, "%d %s", g_set.g.preset + 1, UF_PRESET[g_set.g.preset].name);
    else if (PAGE[i].on >= 0 && !par()[PAGE[i].on]) strcpy(v, "off");
    else value_text(PAGE[i].show, v, n);
}
static void header(const char *l, const char *r) {
    g_oled.clear();
    g_oled.fillRect(0, 0, 128, 9, true);
    g_oled.drawString(1, 1, l, true);
    g_oled.drawString(127 - 6 * (int)strlen(r), 1, r, true);
}
static void draw(uint32_t now) {
    char a[12], b[24];
    if (g_bypass) strcpy(b, "BYPASSED");
    else if (s_page != PG_MAIN) snprintf(b, sizeof b, "%s%s", PAGE[s_page].name, PAGE[s_page].on >= 0 && !par()[PAGE[s_page].on] ? " (off)" : "");
    else strcpy(b, "NINJA WARRIOR");
    if (s_clipAt && now - s_clipAt < 1500) strcpy(a, "IN CLIP");
    else if (UF_Shed(&g_uf)) strcpy(a, "CPU!"); else snprintf(a, sizeof a, "%u%%", cpu_pct());
    header(b, a);
    const int rows = 6;
    if (s_line < s_top) s_top = s_line;
    if (s_line > s_top + rows - 1) s_top = s_line - rows + 1;
    for (int i = 0; i < rows && s_top + i < lines(); i++) {
        const int y = 11 + 9 * i;
        const bool sel = s_top + i == s_line;
        line_text(s_top + i, a, b, sizeof b);
        if (sel && !s_edit) g_oled.fillRect(0, y - 1, 128, 9, true);
        g_oled.drawString(2, y, a, sel && !s_edit);
        const int w = 6 * (int)strlen(b);
        if (sel && s_edit) g_oled.fillRect(124 - w, y - 1, w + 4, 9, true);
        g_oled.drawString(126 - w, y, b, sel);
    }
    g_oled.flush();
}
static void draw_splash(void) {
    g_oled.clear();
    for (int i = 0; i < 1024; i++)
        for (int k = 0; k < 8; k++) if (SPLASH[i] >> k & 1) g_oled.setPixel(i & 127, (i >> 7) * 8 + k, true);
    g_oled.flush();
}

/* ---- tuner ------------------------------------------------------------------- */
static float s_hz;                     /* kept fresh by the main loop */
static void tuner(bool on) { s_tuner = on; s_hz = 0.0f; UF_SetTuner(&g_uf, on); }
static void draw_tuner(void) {
    static const char *const NAME[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const float hz = s_hz;
    char b[24];
    header("TUNER", "A = 440");
    g_oled.drawHLine(4, 50, 121);
    for (int c = -50; c <= 50; c += 10) g_oled.drawVLine(64 + c * 12 / 10, c ? 48 : 44, c ? 5 : 13);
    if (hz > 20.0f) {
        const float m = 69.0f + 12.0f * log2f(hz / 440.0f);
        const int n = (int)floorf(m + 0.5f), cents = (int)lroundf(100.0f * (m - (float)n));
        snprintf(b, sizeof b, "%s%d", NAME[wrap(n, 12)], n / 12 - 1);
        g_oled.drawStringLarge(64 - 6 * (int)strlen(b), 15, b, false);
        snprintf(b, sizeof b, "%.1fHz", (double)hz); g_oled.drawString(2, 34, b, false);
        snprintf(b, sizeof b, "%+d ct", cents); g_oled.drawString(126 - 6 * (int)strlen(b), 34, b, false);
        const bool good = cents >= -2 && cents <= 2;
        if (good) { g_oled.drawStringLarge(4, 15, ">", false); g_oled.drawStringLarge(112, 15, "<", false); }
        g_oled.fillRect(64 + cents * 12 / 10 - (good ? 4 : 1), 45, good ? 9 : 3, 11, true);
    } else g_oled.drawString(34, 20, "play a note", false);
    g_oled.flush();
}

/* ---- what the controls do ------------------------------------------------------ */
static void edit(int d) {
    if (s_page == PG_MAIN) { step_preset(d); return; }
    const int id = item_id();
    if (id >= P_COUNT) {
        if (id == G_OUT) g_set.g.out = (uint16_t)wrap(g_set.g.out + d, UF_OUTS);
        if (id == G_LEVEL) g_set.g.level = (uint16_t)clampi(g_set.g.level + d, 0, LEVEL_MAX);
        if (id == G_INPUT) g_set.g.input = (uint16_t)clampi(g_set.g.input + d, 0, INPUT_MAX);
        if (id == G_HOLD && (d & 1)) g_set.g.hold = !g_set.g.hold;
        push_globals(); changed(); return;
    }
    const uf_range &r = UF_RANGE[id];
    const float note = NOTE[par()[P_DLY_NOTE]];
    int v = is_list(id) ? wrap(par()[id] + d, id == P_CAB_TYPE ? UF_CabCount() : r.max + 1) : par()[id] + d * r.step;
    if (id == P_DLY_MS) v = clampi(v, r.min, (int)UF_EchoMaxMs(par()[P_DLY_TYPE]));
    set(id, clampi(v, r.min, r.max));
    if (id == P_MOD_TYPE) {            /* start from the unit's own settings */
        uint16_t k[3]; UF_ModStock(par()[id], k);
        set(P_MOD_RATE, k[0]); set(P_MOD_DEPTH, k[1]); set(P_MOD_MIX, k[2]);
    }
    if (id == P_DLY_NOTE) { g_beat = (float)par()[P_DLY_MS] / note; tempo_to_delay(); }       /* same tempo, new note */
}
static void push(void) {
    if (s_page == PG_MAIN) {
        if (s_line == PG_MAIN) s_edit = !s_edit;
        else if (s_line == PG_TUNER) tuner(true);
        else { s_page = s_line; s_line = s_top = 0; s_edit = false; }
    } else if (item_id() == G_BACK) { s_line = s_page; s_page = PG_MAIN; s_top = 0; s_edit = false; }
    else s_edit = !s_edit;
}
/* BACK: editing = undo the edit; in a section = main page; main page = top line */
static void back(void) {
    if (s_edit) {
        s_edit = false;
        if (memcmp(&g_set, &s_undo, sizeof g_set)) { g_set = s_undo; push_globals(); load_preset(); edited(); }
    } else if (s_page != PG_MAIN) { s_line = s_page; s_page = PG_MAIN; s_top = 0; }
    else s_line = 0;
}
static void hold(void) {
    const int pg = s_page == PG_MAIN ? s_line : s_page;
    if (pg == PG_MAIN) factory_preset();
    else if (PAGE[pg].on >= 0) set(PAGE[pg].on, !par()[PAGE[pg].on]);
    s_edit = false;
}

/* ---- input test: hold KEY for 3 seconds, tap it to leave ---------------------
 * Live level of every control (0 = pressed or closed), and the names of the last
 * pins that moved, on any free pin: a wire on the wrong pin shows up by name. */
static void input_test(void) {
    static const uint8_t WATCH[] = { PC(0), PC(1), PC(2), PC(5), PB(1), PC(3), PC(4),
        PA(0), PA(1), PA(2), PA(3), PA(4), PA(5), PA(6), PA(7), PA(9), PA(10), PA(15), PB(0), PB(3), PB(4), PB(5),
        PB(8), PB(9), PB(10), PB(11), PC(8), PC(9), PC(10), PC(11), PC(12), PC(14), PC(15), PD(2) };
    enum { N = sizeof WATCH };
    bool was[N]; char moved[4][4] = { "", "", "", "" }, b[24];
    for (int i = 0; i < N; i++) pinMode(WATCH[i], INPUT_PULLUP);
    board_delay_ms(5);
    for (int i = 0; i < N; i++) was[i] = gpio_read(WATCH[i]);
    const int32_t from = s_detents;
    bool released = false;
    for (uint32_t drawn = 0;;) {
        const uint32_t now = millis();
        for (int i = 0; i < N; i++) {
            const bool v = gpio_read(WATCH[i]);
            if (v == was[i]) continue;
            was[i] = v;
            snprintf(b, sizeof b, "%c%d", 'A' + (WATCH[i] >> 4), WATCH[i] & 15);
            int k = 0;
            while (k < 3 && strcmp(moved[k], b)) k++;
            for (; k > 0; k--) memcpy(moved[k], moved[k - 1], 4);
            memcpy(moved[0], b, 4);
        }
        if (!board_key()) released = true; else if (released) break;
        enc_learn(now);
        UF_Service(&g_uf);
        if (now - drawn > 100) {
            drawn = now;
            header("INPUT TEST", "KEY=exit");
            snprintf(b, sizeof b, "TRA C0 %d  TRB C1 %d", was[0], was[1]); g_oled.drawString(2, 11, b, false);
            snprintf(b, sizeof b, "PSH C2 %d  CON C5 %d", was[2], was[3]); g_oled.drawString(2, 20, b, false);
            snprintf(b, sizeof b, "BAK B1 %d  IN %d%%", was[4], (int)(UF_InputPeak(&g_uf) * 100.0f)); g_oled.drawString(2, 29, b, false);
            snprintf(b, sizeof b, "FOOT C3 %d TAP C4 %d", was[5], was[6]); g_oled.drawString(2, 38, b, false);
            snprintf(b, sizeof b, "Clicks %d%s", (int)(s_detents - from), s_encHalf ? " (half)" : ""); g_oled.drawString(2, 47, b, false);
            snprintf(b, sizeof b, "Moved %s %s %s %s", moved[0], moved[1], moved[2], moved[3]); g_oled.drawString(2, 56, b, false);
            g_oled.flush();
        }
        board_delay_ms(1);
    }
    while (board_key()) board_delay_ms(1);
    board_delay_ms(30);
}

int main(void) {
    board_init();
    b_foot.begin();
    board_delay_ms(20);
    if (digitalRead(PIN_FOOT) == LOW) board_usb_drive();   /* footswitch held at power-on */
    load_settings();

    UF_Init(&g_uf, &g_echo, &g_verb, &g_cab);
    push_globals(); load_preset(); UF_Service(&g_uf);
    gpio_config(PIN_DAC_UNMUTE, GPIO_OUT, GPIO_NOPULL, 0, false, 0);
    audio_start(audio_cb);
    gpio_write(PIN_DAC_UNMUTE, 1);

    gpio_config(PIN_STATUS_LED, GPIO_OUT, GPIO_NOPULL, 0, false, 0);
    pinMode(PIN_ENC_A, INPUT_PULLUP); pinMode(PIN_ENC_B, INPUT_PULLUP);
    attachInterrupt(PIN_ENC_A, enc_isr, CHANGE); attachInterrupt(PIN_ENC_B, enc_isr, CHANGE);
    b_key.begin(); b_push.begin(); b_tap.begin(); b_ok.begin(); b_back.begin();
    g_oled.init(OLED_SDA_PIN, OLED_SCL_PIN, OLED_I2C_ADDR);        /* harmless without an OLED */

    draw_splash();                     /* audio is already running; any control skips it */
    const uint32_t splashAt = millis();
    bool splash = true;

    int32_t seen = s_detents;
    uint32_t drawnAt = 0, late = audio_late_blocks(), lateAt = 0;
    bool redraw = false, frozen = false;
    for (;;) {
        const uint32_t now = millis();
        const int32_t d = s_detents - seen;
        Button *const pushes[] = { &b_push, &b_ok };
        bool other = false;            /* foot, KEY and tap are not part of an edit: BACK keeps them */
        enc_learn(now);
        if (s_tuner) {                 /* any control leaves the tuner, and does nothing else */
            bool leave = d != 0;
            Button *const all[] = { &b_push, &b_ok, &b_back, &b_foot, &b_key, &b_tap };
            for (Button *b : all) if (b->poll(now) == 3) { b->fired = true; leave = true; }
            seen += d;
            if (leave) { tuner(false); redraw = true; }
        } else {
            if (d) {
                seen += d; redraw = true;
                if (s_edit) edit((int)d); else s_line = clampi(s_line + (int)d, 0, lines() - 1);
            }
            int e;
            for (Button *b : pushes) {         /* CONFIRM does the same as the encoder push */
                e = b->poll(now);
                if (e == 1) { push(); s_undo = g_set; redraw = true; }
                if (e == 2) { hold(); redraw = true; }
            }
            e = b_back.poll(now);
            if (e == 1 || e == 2) { back(); redraw = true; }
            e = b_foot.poll(now);
            if (e == 1) { toggle_bypass(); redraw = true; }
            if (e == 2) { step_preset(1); other = redraw = true; }
            e = b_key.poll(now);
            if (e == 1) { step_preset(1); other = redraw = true; }
            if (e == 2) { toggle_bypass(); redraw = true; }
            if (b_key.down && now - b_key.t > 3000) {        /* the hold also toggled bypass: undo that */
                toggle_bypass(); input_test(); seen = s_detents; splash = false; redraw = true;
            }
            e = b_tap.poll(now);
            if (e == 3 && tap(now)) other = redraw = true;
            if (e == 2) { if (g_set.g.hold) UF_SetFreeze(&g_uf, frozen = true); else tuner(true); redraw = true; }
            if (frozen && !b_tap.down) { UF_SetFreeze(&g_uf, frozen = false); redraw = true; }
            if (other) s_undo = g_set;
        }
        UF_Service(&g_uf);
        if (s_tuner) s_hz = UF_TunerHz(&g_uf);         /* one slice of the work per call: call it every time round */

        if (g_dirty && now - g_changedAt > 3000) save_settings();

        /* LEDs: on = effect on; the board LED flickers if a block was ever missed */
        if (audio_late_blocks() != late) { late = audio_late_blocks(); lateAt = now | 1u; }
        const bool warn = lateAt && now - lateAt < 1000;
        gpio_write(PIN_STATUS_LED, !g_bypass && !s_tuner);
        gpio_write(BOARD_LED_PIN, warn ? ((now >> 6) & 1u) : !g_bypass);

        if (UF_InputPeak(&g_uf) > 0.985f) { if (!s_clipAt || now - s_clipAt > 1500) redraw = true; s_clipAt = now | 1u; }
        if (splash && (redraw || now - splashAt > 2500)) { splash = false; redraw = true; }
        if (!splash && (redraw || now - drawnAt > (s_tuner ? 80u : 1000u))) {
            if (s_tuner) draw_tuner(); else draw(now);
            drawnAt = now; redraw = false;
        }
        board_delay_ms(2);
    }
}
