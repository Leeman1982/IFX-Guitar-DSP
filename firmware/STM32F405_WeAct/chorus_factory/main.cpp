/*
 * Chorus Factory: twelve classic chorus units in one stereo pedal.
 * WeAct STM32F405RGT6 + PCM1808 (mono in) + PCM5102 (stereo out).
 *
 *   DMA interrupt:  CF_Process (chorus_factory.c)
 *   main loop:      OLED, encoder, buttons, model loading, saving settings
 *
 * Works with nothing but the audio modules: the on-board KEY steps through the
 * units (hold = bypass).
 */
#include <stdio.h>
#include <string.h>
#include "Arduino.h"
#include "ifx_board_config.h"
#include "sh1106_oled.h"
extern "C" {
#include "audio_i2s.h"
}
#include "chorus_factory.h"
#include "settings.h"

static_assert(SET_UNITS == CF_UNIT_COUNT, "update SET_UNITS and the settings MAGIC");

static ChorusFactory g_cf;             /* in CCM: fastest, and DMA never touches it */
static SH1106 g_oled;
static cf_settings g_set;
static bool g_bypass, g_dirty;
static uint32_t g_changedAt;

/* ---- audio ---------------------------------------------------------------- */
static volatile uint32_t g_cycles;     /* slowly falling peak, per block */
static void audio_cb(const float *in, float *left, float *right, int n) {
    uint32_t t0 = board_cycles();
    CF_Process(&g_cf, in, left, right, n);
    uint32_t c = board_cycles() - t0, p = g_cycles;
    g_cycles = c > p ? c : p - (p >> 9);
}
static unsigned cpu_pct(void) { return (unsigned)(g_cycles / ((SystemCoreClock / 48000u) * AUDIO_FRAMES / 100u)); }

/* ---- settings <-> engine -------------------------------------------------- */
static void defaults(void) {
    memset(&g_set, 0, sizeof g_set);
    g_set.unit = CF_CE2; g_set.level = 40;
    for (int u = 0; u < CF_UNIT_COUNT; u++)
        for (int k = 0; k < CF_KNOBS; k++) g_set.u[u].knob[k] = (uint8_t)(CF_UNITS[u].mode[0].knob[k] * 200.0f + 0.5f);
}
static void push_knobs(void) { for (int k = 0; k < CF_KNOBS; k++) CF_SetKnob(&g_cf, k, g_set.u[g_set.unit].knob[k] / 200.0f); }
static void push_globals(void) {
    CF_SetMono(&g_cf, g_set.mono); CF_SetHiss(&g_cf, g_set.hiss / 200.0f); CF_SetLevelDb(&g_cf, (float)g_set.level - 40.0f);
}
static void select_unit(void) { CF_Select(&g_cf, g_set.unit, g_set.u[g_set.unit].mode); push_knobs(); }
static void changed(void) { g_dirty = true; g_changedAt = millis(); }

static void sanitize(void) {
    if (g_set.unit >= CF_UNIT_COUNT) g_set.unit = 0;
    for (int u = 0; u < CF_UNIT_COUNT; u++) if (g_set.u[u].mode >= CF_UNITS[u].modes) g_set.u[u].mode = 0;
}

static int wrap(int v, int n) { return ((v % n) + n) % n; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void step_unit(int d) { g_set.unit = (uint8_t)wrap(g_set.unit + d, CF_UNIT_COUNT); select_unit(); changed(); }
static void step_mode(int d) {         /* a mode is a different circuit setting: load its own knobs */
    auto &s = g_set.u[g_set.unit];
    const cf_unit &u = CF_UNITS[g_set.unit];
    s.mode = (uint8_t)wrap(s.mode + d, u.modes);
    for (int k = 0; k < CF_KNOBS; k++) s.knob[k] = (uint8_t)(u.mode[s.mode].knob[k] * 200.0f + 0.5f);
    select_unit(); changed();
}
static void toggle_bypass(void) { g_bypass = !g_bypass; CF_SetBypass(&g_cf, g_bypass); }

/* ---- encoder and buttons --------------------------------------------------- */
static volatile int32_t s_detents;
static void enc_isr(void) {
    static const int8_t T[16] = { 0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0 };
    static uint8_t last = 3;
    static int8_t acc;
    uint8_t ab = (uint8_t)((digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B));
    acc = (int8_t)(acc + T[(last << 2) | ab]);
    last = ab;
    if (ab == 3) {                     /* resting position: a detent, whatever bounced */
        if (acc >= 2) s_detents++; else if (acc <= -2) s_detents--;
        acc = 0;
    }
}
struct Button {
    uint8_t pin; bool down, fired; uint32_t t;
    void begin(void) { if (pin != BOARD_KEY_PIN) pinMode(pin, INPUT_PULLUP); }      /* KEY: set up by board_init */
    /* 0 nothing, 1 tap (on release), 2 held 600 ms */
    int poll(uint32_t now) {
        bool d = pin == BOARD_KEY_PIN ? board_key() : digitalRead(pin) == LOW;
        if (d != down && now - t > 25) { down = d; t = now; if (d) fired = false; else if (!fired) return 1; }
        if (down && !fired && now - t > 600) { fired = true; return 2; }
        return 0;
    }
};
static Button b_key = { BOARD_KEY_PIN, false, false, 0 }, b_push = { PIN_ENC_PUSH, false, false, 0 },
              b_foot = { PIN_FOOT, false, false, 0 };

#if CF_POTS
static void pots_begin(void) {
    for (uint8_t i = 0; i < 4; i++) gpio_config(PA(i), GPIO_ANALOG, GPIO_NOPULL, 0, false, 0);
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN; (void)RCC->APB2ENR;
    ADC->CCR = ADC_CCR_ADCPRE_0;                          /* 84 MHz / 4 = 21 MHz */
    ADC1->SMPR2 = 0x00000FFFu;                            /* 480 cycles, channels 0-3 */
    ADC1->CR2 = ADC_CR2_ADON;
    board_delay_us(10);
}
static bool pots_poll(void) {
    static float smooth[4] = { -1, -1, -1, -1 }, used[4];
    bool any = false;
    for (uint8_t i = 0; i < 4; i++) {
        ADC1->SQR3 = i; ADC1->CR2 |= ADC_CR2_SWSTART;
        while (!(ADC1->SR & ADC_SR_EOC)) { }
        float v = (float)ADC1->DR * (1.0f / 4095.0f);
        if (smooth[i] < 0) { smooth[i] = used[i] = v; continue; }   /* a stored setting wins until the pot moves */
        smooth[i] += 0.3f * (v - smooth[i]);
        if (fabsf(smooth[i] - used[i]) < 0.012f) continue;
        used[i] = smooth[i]; any = true;
        if (i < 3) g_set.u[g_set.unit].knob[i] = (uint8_t)clampi((int)(smooth[i] * 204.0f - 2.0f), 0, 200);
        else g_set.level = (uint8_t)clampi((int)(smooth[i] * 47.0f), 0, 46);
    }
    if (any) { push_knobs(); push_globals(); changed(); }
    return any;
}
#endif

/* ---- display ---------------------------------------------------------------- */
enum { IT_UNIT, IT_MODE, IT_RATE, IT_DEPTH, IT_EFFECT, IT_OUT, IT_HISS, IT_LEVEL, IT_COUNT };
static int s_item, s_top;
static bool s_edit;

static void item_text(int it, char *name, char *val, size_t n) {
    static const char *const N[IT_COUNT] = { "Unit", "Mode", "Rate", "Depth", "Effect", "Output", "Hiss", "Level" };
    const auto &s = g_set.u[g_set.unit];
    const cf_unit &u = CF_UNITS[g_set.unit];
    strcpy(name, N[it]);
    switch (it) {
    case IT_UNIT:   snprintf(val, n, "%d/%d", g_set.unit + 1, CF_UNIT_COUNT); break;
    case IT_MODE:   snprintf(val, n, "%s", u.mode[s.mode].name); break;
    case IT_RATE:   snprintf(val, n, "%.2fHz", (double)CF_RateHz(g_set.unit, s.mode, s.knob[0] / 200.0f)); break;
    case IT_DEPTH:  case IT_EFFECT: snprintf(val, n, "%.1f", (double)s.knob[it - IT_RATE] / 20.0); break;
    case IT_OUT:    strcpy(val, g_set.mono ? "MONO" : "STEREO"); break;
    case IT_HISS:   snprintf(val, n, "%d%%", g_set.hiss / 2); break;
    default:        snprintf(val, n, "%ddB", g_set.level - 40); break;
    }
}
static void draw(void) {
    char a[12], b[20];
    g_oled.clear();
    g_oled.fillRect(0, 0, 128, 9, true);
    g_oled.drawString(1, 1, g_bypass ? "BYPASSED" : "CHORUS FACTORY", true);
    snprintf(b, sizeof b, "%u%%", cpu_pct());
    g_oled.drawString(127 - 6 * (int)strlen(b), 1, b, true);
    const char *nm = CF_UNITS[g_set.unit].name;
    g_oled.drawStringLarge((128 - 12 * (int)strlen(nm)) / 2, 12, nm);
    if (s_item < s_top) s_top = s_item;
    if (s_item > s_top + 3) s_top = s_item - 3;
    for (int i = 0; i < 4; i++) {
        const int it = s_top + i, y = 29 + 9 * i;
        const bool sel = it == s_item;
        item_text(it, a, b, sizeof b);
        if (sel && !s_edit) g_oled.fillRect(0, y - 1, 128, 9, true);
        g_oled.drawString(2, y, a, sel && !s_edit);
        const int w = 6 * (int)strlen(b);
        if (sel && s_edit) g_oled.fillRect(124 - w, y - 1, w + 4, 9, true);
        g_oled.drawString(126 - w, y, b, sel);
    }
    g_oled.flush();
}
static void edit(int d) {
    auto &s = g_set.u[g_set.unit];
    switch (s_item) {
    case IT_UNIT: step_unit(d); return;
    case IT_MODE: step_mode(d); return;
    case IT_RATE: case IT_DEPTH: case IT_EFFECT: {
        uint8_t &k = s.knob[s_item - IT_RATE];
        k = (uint8_t)clampi(k + 4 * d, 0, 200); push_knobs(); break;
    }
    case IT_OUT:  if (d & 1) g_set.mono = !g_set.mono; break;
    case IT_HISS: g_set.hiss = (uint8_t)clampi(g_set.hiss + 10 * d, 0, 200); break;
    default:      g_set.level = (uint8_t)clampi(g_set.level + d, 0, 46); break;
    }
    push_globals(); changed();
}

int main(void) {
    board_init();
    b_foot.begin();
    board_delay_ms(20);
    if (digitalRead(PIN_FOOT) == LOW) board_usb_drive();   /* footswitch held at power-on */
    settings_tidy();
    defaults();
    settings_load(&g_set);
    sanitize();

    CF_Init(&g_cf);
    push_globals(); select_unit(); CF_Service(&g_cf);
    gpio_config(PIN_DAC_UNMUTE, GPIO_OUT, GPIO_NOPULL, 0, false, 0);
    audio_start(audio_cb);
    gpio_write(PIN_DAC_UNMUTE, 1);

    gpio_config(PIN_STATUS_LED, GPIO_OUT, GPIO_NOPULL, 0, false, 0);
    pinMode(PIN_ENC_A, INPUT_PULLUP); pinMode(PIN_ENC_B, INPUT_PULLUP);
    attachInterrupt(PIN_ENC_A, enc_isr, CHANGE); attachInterrupt(PIN_ENC_B, enc_isr, CHANGE);
    b_key.begin(); b_push.begin();
#if CF_POTS
    pots_begin();
#endif
    g_oled.init(OLED_SDA_PIN, OLED_SCL_PIN, OLED_I2C_ADDR);        /* harmless without an OLED */

    int32_t seen = s_detents;
    uint32_t drawnAt = 0, late = audio_late_blocks(), lateAt = 0;
    bool redraw = true;
    for (;;) {
        const uint32_t now = millis();
        const int32_t d = s_detents - seen;
        if (d) {
            seen += d; redraw = true;
            if (s_edit) edit((int)d); else s_item = clampi(s_item + (int)d, 0, IT_COUNT - 1);
        }
        int e = b_push.poll(now);
        if (e == 1) { s_edit = !s_edit; redraw = true; }
        if (e == 2) { step_mode(0); redraw = true; }                /* hold: this mode's stock settings */
        e = b_foot.poll(now);
        if (e == 1) { toggle_bypass(); redraw = true; }
        if (e == 2) { step_unit(1); redraw = true; }
        e = b_key.poll(now);
        if (e == 1) { step_unit(1); redraw = true; }
        if (e == 2) { toggle_bypass(); redraw = true; }
#if CF_POTS
        redraw |= pots_poll();
#endif
        CF_Service(&g_cf);

        if (g_dirty && now - g_changedAt > 3000) { g_dirty = false; settings_save(&g_set); }

        /* LEDs: on = effect on; the board LED flickers if a block was ever missed */
        if (audio_late_blocks() != late) { late = audio_late_blocks(); lateAt = now | 1u; }
        const bool warn = lateAt && now - lateAt < 1000;
        gpio_write(PIN_STATUS_LED, !g_bypass);
        gpio_write(BOARD_LED_PIN, warn ? ((now >> 6) & 1u) : !g_bypass);

        if (redraw || now - drawnAt > 1000) { draw(); drawnAt = now; redraw = false; }
        board_delay_ms(2);
    }
}
