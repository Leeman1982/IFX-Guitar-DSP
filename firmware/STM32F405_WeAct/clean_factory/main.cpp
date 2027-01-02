/*
 * 80s Clean Factory: compressor, chorus, delay and reverb in one stereo pedal.
 * WeAct STM32F405RGT6 + PCM1808 (mono in) + PCM5102 (stereo out).
 *
 *   DMA interrupt:  CL_Process (clean_factory.c)
 *   main loop:      OLED, encoder, buttons, tap tempo, saving settings
 *
 * Works with nothing but the audio modules: the on-board KEY steps through the
 * presets (hold = bypass).
 */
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

static_assert(sizeof(cl_settings) % 4 == 0 && SET_WORDS <= FLASH_LOG_MAX_WORDS, "settings size");

static CleanFactory g_cl;                                        /* CCM: fastest          */
__attribute__((section(".sram"))) static cl_echo g_echo;         /* 58 KB                 */
__attribute__((section(".sram"))) static cl_verb g_verb;         /* 46 KB                 */
static SH1106 g_oled;
static cl_settings g_set;
static bool g_bypass, g_dirty;
static uint32_t g_changedAt;

/* ---- audio ---------------------------------------------------------------- */
#define BLOCK_CYCLES ((float)AUDIO_FRAMES * 168.0e6f / 47991.07f)
static volatile uint32_t g_cycles;     /* slowly falling peak, per block */
static void audio_cb(const float *in, float *left, float *right, int n) {
    uint32_t t0 = board_cycles();
    CL_Process(&g_cl, in, left, right, n);
    uint32_t c = board_cycles() - t0, p = g_cycles;
    g_cycles = c > p ? c : p - (p >> 9);
    CL_ReportLoad(&g_cl, (float)c * (1.0f / BLOCK_CYCLES));
}
static unsigned cpu_pct(void) { return (unsigned)((float)g_cycles * (100.0f / BLOCK_CYCLES)); }

/* ---- settings <-> engine -------------------------------------------------- */
static uint16_t *par(void) { return g_set.p[g_set.preset]; }
static void defaults(void) {
    memset(&g_set, 0, sizeof g_set);
    g_set.level = 40;
    for (int i = 0; i < CL_PRESETS; i++) memcpy(g_set.p[i], CL_PRESET[i].p, sizeof g_set.p[i]);
}
static void sanitize(void) {           /* CL_Set clamps the parameters */
    if (g_set.preset >= CL_PRESETS) g_set.preset = 0;
    if (g_set.level > 46) g_set.level = 40;
}
static void changed(void) { g_dirty = true; g_changedAt = millis(); }
static void set(int id, int v) { CL_Set(&g_cl, id, v); par()[id] = g_cl.p[id]; changed(); }
static void push_globals(void) { CL_SetMono(&g_cl, g_set.mono); CL_SetLevelDb(&g_cl, (float)g_set.level - 40.0f); }
static void load_preset(void) { CL_Load(&g_cl, par()); memcpy(par(), g_cl.p, sizeof g_cl.p); }
static int wrap(int v, int n) { return ((v % n) + n) % n; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void step_preset(int d) { g_set.preset = (uint16_t)wrap(g_set.preset + d, CL_PRESETS); load_preset(); changed(); }
static void factory_preset(void) { memcpy(par(), CL_PRESET[g_set.preset].p, sizeof g_set.p[0]); load_preset(); changed(); }
static void toggle_bypass(void) { g_bypass = !g_bypass; CL_SetBypass(&g_cl, g_bypass); }

/* ---- tap tempo -------------------------------------------------------------- */
static const float NOTE[3] = { 1.0f, 0.75f, 0.5f };
static float g_beat;                   /* ms per quarter note, 0 = not tapped yet */
static void tempo_to_delay(void) {
    float ms = g_beat * NOTE[par()[P_DLY_NOTE]];
    while (ms > cl_echo_max_ms(par()[P_DLY_TYPE])) ms *= 0.5f;   /* too slow for the memory: halve it */
    set(P_DLY_MS, (int)(ms + 0.5f));
}
static bool tap(uint32_t now) {        /* average of the last taps of one run */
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
 * Main page: preset, the four sections, output.  Push opens a section, hold
 * switches it on or off.  Inside: push a line to edit it, push again when done. */
enum { PG_MAIN, PG_COMP, PG_CHORUS, PG_DELAY, PG_REVERB, PG_OUT, PAGES };
enum { G_MONO = P_COUNT, G_LEVEL, G_BACK };
struct Item { const char *name; uint8_t id; };
static const Item COMP[] = { { "Type", P_CMP_TYPE }, { "Sustain", P_CMP_AMT }, { "Level", P_CMP_LVL } },
    CHORUS[] = { { "Type", P_CHO_TYPE }, { "Rate", P_CHO_RATE }, { "Depth", P_CHO_DEPTH }, { "Effect", P_CHO_MIX } },
    DELAY[] = { { "Type", P_DLY_TYPE }, { "Time", P_DLY_MS }, { "Tap note", P_DLY_NOTE }, { "Repeats", P_DLY_FB }, { "Mod", P_DLY_MOD }, { "Mix", P_DLY_MIX } },
    REVERB[] = { { "Type", P_REV_TYPE }, { "Decay", P_REV_DECAY }, { "Tone", P_REV_TONE }, { "PreDelay", P_REV_PRE }, { "Mix", P_REV_MIX } },
    OUTPUTS[] = { { "Output", G_MONO }, { "Level", G_LEVEL } };
static const struct { const char *name; const Item *it; uint8_t n; int8_t on; } PAGE[PAGES] = {
    { "PRESET", nullptr, PAGES, -1 }, { "COMP", COMP, 3, P_CMP_ON }, { "CHORUS", CHORUS, 4, P_CHO_ON }, { "DELAY", DELAY, 6, P_DLY_ON },
    { "REVERB", REVERB, 5, P_REV_ON }, { "OUTPUT", OUTPUTS, 2, -1 } };
static int s_page, s_line, s_top;
static bool s_edit;
static cl_settings s_undo;             /* the settings when this edit began: BACK restores them */
static int lines(void) { return s_page == PG_MAIN ? (int)PAGES : PAGE[s_page].n + 1; }       /* +1: Back */
static int item_id(void) { return s_line < PAGE[s_page].n ? PAGE[s_page].it[s_line].id : (int)G_BACK; }

static void value_text(int id, char *v, size_t n) {
    const uint16_t *p = par();
    switch (id) {
    case P_CMP_TYPE:  snprintf(v, n, "%s", CL_COMP_NAME[p[id]]); break;
    case P_CHO_TYPE:  snprintf(v, n, "%s", CL_CHORUS[p[id]].name); break;
    case P_DLY_TYPE:  snprintf(v, n, "%s", CL_ECHO_NAME[p[id]]); break;
    case P_REV_TYPE:  snprintf(v, n, "%s", CL_VERB_NAME[p[id]]); break;
    case P_CMP_LVL:   snprintf(v, n, "%+.1fdB", (double)p[id] * 0.12 - 12.0); break;
    case P_CHO_RATE:  { const cl_chorus &c = CL_CHORUS[p[P_CHO_TYPE]]; snprintf(v, n, "%.2fHz", (double)CF_RateHz(c.unit, c.mode, p[id] / 200.0f)); break; }
    case P_DLY_MS:    snprintf(v, n, "%dms", clampi(p[id], 0, (int)cl_echo_max_ms(p[P_DLY_TYPE]))); break;
    case P_DLY_NOTE:  { static const char *const N[3] = { "1/4", "1/8 DOT", "1/8" }; strcpy(v, N[p[id]]); break; }
    case P_REV_DECAY: if (p[P_REV_TYPE] == CL_NONLIN) snprintf(v, n, "%dms", p[id] * 10); else snprintf(v, n, "%.1fs", (double)p[id] * 0.1); break;
    case P_REV_TONE:  snprintf(v, n, "%.1fkHz", (double)CL_ToneHz(p[id]) * 0.001); break;
    case P_REV_PRE:   snprintf(v, n, "%dms", p[id]); break;
    case G_MONO:      strcpy(v, g_set.mono ? "MONO" : "STEREO"); break;
    case G_LEVEL:     snprintf(v, n, "%ddB", g_set.level - 40); break;
    case G_BACK:      v[0] = 0; break;
    default:          snprintf(v, n, "%.1f", (double)p[id] / 20.0); break;
    }
}
static void line_text(int i, char *a, char *v, size_t n) {
    static const uint8_t TYPE[PAGES] = { 0, P_CMP_TYPE, P_CHO_TYPE, P_DLY_TYPE, P_REV_TYPE, G_MONO };
    if (s_page != PG_MAIN) {
        const bool back = i >= PAGE[s_page].n;
        strcpy(a, back ? "< Back" : PAGE[s_page].it[i].name);
        value_text(back ? (int)G_BACK : PAGE[s_page].it[i].id, v, n);
        return;
    }
    strcpy(a, PAGE[i].name);
    if (i == 0) snprintf(v, n, "%d %s", g_set.preset + 1, CL_PRESET[g_set.preset].name);
    else if (PAGE[i].on >= 0 && !par()[PAGE[i].on]) strcpy(v, "off");
    else value_text(TYPE[i], v, n);
}
static void draw(void) {
    char a[12], b[24];
    g_oled.clear();
    g_oled.fillRect(0, 0, 128, 9, true);
    const bool inner = s_page != PG_MAIN;
    if (g_bypass) strcpy(b, "BYPASSED");
    else if (inner) snprintf(b, sizeof b, "%s%s", PAGE[s_page].name, PAGE[s_page].on >= 0 && !par()[PAGE[s_page].on] ? " (off)" : "");
    else strcpy(b, "80S CLEAN");
    g_oled.drawString(1, 1, b, true);
    if (g_cl.shed) strcpy(b, "CPU: NO VERB"); else snprintf(b, sizeof b, "%u%%", cpu_pct());
    g_oled.drawString(127 - 6 * (int)strlen(b), 1, b, true);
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
static void edit(int d) {
    if (s_page == PG_MAIN) { step_preset(d); return; }
    const int id = item_id();
    if (id == G_MONO) { if (d & 1) g_set.mono = !g_set.mono; push_globals(); changed(); return; }
    if (id == G_LEVEL) { g_set.level = (uint16_t)clampi(g_set.level + d, 0, 46); push_globals(); changed(); return; }
    const cl_range &r = CL_RANGE[id];
    const float note = NOTE[par()[P_DLY_NOTE]];
    int v = par()[id] + d * r.step;
    if (id == P_CMP_TYPE || id == P_CHO_TYPE || id == P_DLY_TYPE || id == P_REV_TYPE || id == P_DLY_NOTE) v = wrap(par()[id] + d, r.max + 1);
    if (id == P_DLY_MS) v = clampi(v, r.min, (int)cl_echo_max_ms(par()[P_DLY_TYPE]));
    set(id, clampi(v, r.min, r.max));
    if (id == P_CHO_TYPE) {            /* start from the unit's own settings */
        const cl_chorus &c = CL_CHORUS[par()[id]];
        for (int k = 0; k < 3; k++) set(P_CHO_RATE + k, (int)(CF_UNITS[c.unit].mode[c.mode].knob[k] * 200.0f + 0.5f));
    }
    if (id == P_DLY_NOTE) { g_beat = (float)par()[P_DLY_MS] / note; tempo_to_delay(); }       /* same tempo, new note */
}
static void push(void) {
    if (s_page == PG_MAIN) {
        if (s_line == 0) s_edit = !s_edit; else { s_page = s_line; s_line = s_top = 0; s_edit = false; }
    } else if (item_id() == G_BACK) { s_line = s_page; s_page = PG_MAIN; s_top = 0; s_edit = false; }
    else s_edit = !s_edit;
}
/* BACK: editing = undo the edit; in a section = main page; main page = top line */
static void back(void) {
    if (s_edit) {
        s_edit = false;
        if (memcmp(&g_set, &s_undo, sizeof g_set)) { g_set = s_undo; push_globals(); load_preset(); changed(); }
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
        CL_Service(&g_cl);
        if (now - drawn > 60) {
            drawn = now;
            g_oled.clear();
            g_oled.fillRect(0, 0, 128, 9, true);
            g_oled.drawString(1, 1, "INPUT TEST  KEY=exit", true);
            snprintf(b, sizeof b, "TRA C0 %d  TRB C1 %d", was[0], was[1]); g_oled.drawString(2, 11, b, false);
            snprintf(b, sizeof b, "PSH C2 %d  CON C5 %d", was[2], was[3]); g_oled.drawString(2, 20, b, false);
            snprintf(b, sizeof b, "BAK B1 %d", was[4]); g_oled.drawString(2, 29, b, false);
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
    flash_log_tidy(SET_MAGIC, SET_WORDS);
    defaults();
    flash_log_load(SET_MAGIC, &g_set, SET_WORDS);
    sanitize();

    CL_Init(&g_cl, &g_echo, &g_verb);
    push_globals(); load_preset(); CL_Service(&g_cl);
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
    bool redraw = false;
    for (;;) {
        const uint32_t now = millis();
        const int32_t d = s_detents - seen;
        if (d) {
            seen += d; redraw = true;
            if (s_edit) edit((int)d); else s_line = clampi(s_line + (int)d, 0, lines() - 1);
        }
        int e = 0;
        Button *const pushes[] = { &b_push, &b_ok };
        for (Button *b : pushes) {         /* CONFIRM does the same as the encoder push */
            e = b->poll(now);
            if (e == 1) { push(); s_undo = g_set; redraw = true; }
            if (e == 2) { hold(); redraw = true; }
        }
        e = b_back.poll(now);
        if (e == 1 || e == 2) { back(); redraw = true; }
        bool other = false;            /* foot, KEY and tap are not part of an edit: BACK keeps them */
        e = b_foot.poll(now);
        if (e == 1) { toggle_bypass(); redraw = true; }
        if (e == 2) { step_preset(1); other = redraw = true; }
        e = b_key.poll(now);
        if (e == 1) { step_preset(1); other = redraw = true; }
        if (e == 2) { toggle_bypass(); redraw = true; }
        if (b_key.down && now - b_key.t > 3000) {        /* the hold also toggled bypass: undo that */
            toggle_bypass(); input_test(); seen = s_detents; splash = false; redraw = true;
        }
        enc_learn(now);
        if (b_tap.poll(now) == 3 && tap(now)) other = redraw = true;
        if (other) s_undo = g_set;
        CL_Service(&g_cl);

        if (g_dirty && now - g_changedAt > 3000) { g_dirty = false; flash_log_save(SET_MAGIC, &g_set, SET_WORDS); }

        /* LEDs: on = effect on; the board LED flickers if a block was ever missed */
        if (audio_late_blocks() != late) { late = audio_late_blocks(); lateAt = now | 1u; }
        const bool warn = lateAt && now - lateAt < 1000;
        gpio_write(PIN_STATUS_LED, !g_bypass);
        gpio_write(BOARD_LED_PIN, warn ? ((now >> 6) & 1u) : !g_bypass);

        if (splash && (redraw || now - splashAt > 2500)) { splash = false; redraw = true; }
        if (!splash && (redraw || now - drawnAt > 1000)) { draw(); drawnAt = now; redraw = false; }
        board_delay_ms(2);
    }
}
