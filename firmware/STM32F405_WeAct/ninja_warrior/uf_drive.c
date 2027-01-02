/* Eight drive pedals:  up 2x > filter > clipper (> filter > clipper) + clean path > down 2x > filter.
 * Filters and curves come from the schematics, see tools/ninja_warrior/front/drives.py. */
#include "uf_front.h"
#include "uf_front_dsp.h"
#include "uf_front_tables.h"
#include <string.h>
const char *const UF_DRIVE_NAME[] = { "TS808", "KLON", "RAT", "DS-1", "BIG MUFF", "FUZZ FACE", "TREBLE BST", "CLEAN BST" };
#define FLOATS(t) ((int)(sizeof(t) / sizeof(float)))

static float knob(float k) { return k >= 0.0f ? uf_min(k, 1.0f) : 0.0f; }               /* NaN: 0 */

void uf_drive_init(uf_drive *d) { memset(d, 0, sizeof *d); d->type = d->want = -1; }
void uf_drive_set(uf_drive *d, bool on, int type, float gain, float tone, float level) {
    type = type < 0 ? 0 : type >= UF_DRIVE_COUNT ? UF_DRIVE_COUNT - 1 : type;
    const uf_drive_model *m = &UF_DRIVE[type];
    const float g = knob(gain) * (float)(UF_NET_POS - 1), t = knob(tone) * (float)(UF_NET_POS - 1), l = knob(level);
    uf_drive_c n; float io[3];
    memset(&n, 0, sizeof n);
    uf_row(&n.pre, UF_DRIVE_NET[m->pre], m->swap ? t : g, UF_NET_POS - 1);
    uf_row(&n.post, UF_DRIVE_NET[m->post], t, UF_NET_POS - 1);
    if (m->mid >= 0) uf_row(&n.mid, UF_DRIVE_NET[m->mid], 0.0f, 0);
    if (m->dry >= 0) uf_row(&n.dry, UF_DRIVE_NET[m->dry], g, UF_NET_POS - 1);
    int j = (int)g;
    if (j > UF_NET_POS - 2) j = UF_NET_POS - 2;
    for (int i = 0; i < 3; i++) { const float *p = &m->gain[j].in + i; io[i] = p[0] + (g - (float)j) * (p[3] - p[0]); }
    for (int i = 0; i < 3; i++) n.pre.c[i] *= io[0];
    n.pre.d *= io[0]; n.mix = io[1];
    n.out = io[2] * UF_DRIVE_TRIM[type] * 4.0f * l * l;
    d->ready = false; __asm volatile("" ::: "memory");              /* the interrupt must not see it half written */
    d->next = n; d->want = type; d->want_on = on;
    __asm volatile("" ::: "memory");
    d->ready = true;
}

static void reset(uf_drive *d) {
    memset(&d->s, 0, sizeof d->s);
    d->mute = 0.0f;
}
/* last filter and gain; the gain moves in a line over the block */
static inline void post(uf_stage_s *s, const uf_stage_c *c, float *x, int n, float g, float dg) {
    UF_POLES(s, c);
    for (float *const end = x + n; x != end; x++) { const float u = *x; *x = g * UF_FILT(u); g += dg; }
    UF_KEEP(s);
}
void uf_drive_run(uf_drive *d, float *x, int n) {
    if (d->ready) {
        d->enable = d->want_on;
        if (d->want == d->type) { d->goal = d->next; d->glide = UF_GLIDE; d->ready = false; }
        else if (d->type < 0 || d->mute <= 0.0f || d->on <= 0.0f) { d->cur = d->next; d->type = d->want; d->glide = 0; reset(d); d->ready = false; }
    }
    if (d->type < 0 || (!d->enable && d->on <= 0.0f)) { if (d->glide) { d->cur = d->goal; d->glide = 0; } d->on = 0.0f; return; }
    const uf_drive_model *m = &UF_DRIVE[d->type];
    const uf_curve *T = &UF_DRIVE_CURVE[d->type];
    float on0 = d->on; const float st = (float)n * (1.0f / 288.0f);       /* 6 ms */
    if (on0 == 0.0f) { reset(d); d->mute = 1.0f; on0 = -2.0f; }              /* switched on: 12 ms for the filters to settle first */
    const float mu0 = d->mute;
    d->on = d->enable ? uf_min(on0 + st, 1.0f) : uf_max(on0 - st, 0.0f);
    if (on0 < 0.0f && d->on == 0.0f) d->on = 1e-6f;              /* 0 means idle */
    d->mute = d->ready ? uf_max(mu0 - st, 0.0f) : uf_min(mu0 + st, 1.0f);              /* still ready: another type waits for silence */
    const bool fade = on0 < 1.0f || d->on < 1.0f || mu0 < 1.0f || d->mute < 1.0f;
    float y[128], clean[128], dry[64];
    if (fade) memcpy(dry, x, (size_t)n * sizeof *x);

    for (int at = 0, c; at < n; at += c) {
        float *const v = x + at, g0 = d->cur.out;
        c = n - at;
        if (d->glide > 0) {                                         /* knobs moved: follow in steps of 16 samples */
            c = 16;
            uf_drive_c *const u = &d->cur; const uf_drive_c *const to = &d->goal;
            const float k = 1.0f / (float)d->glide--;
            uf_turn(&u->pre, &to->pre, &d->s.pre, k); uf_turn(&u->post, &to->post, &d->s.post, k);
            if (m->dry >= 0) uf_turn(&u->dry, &to->dry, &d->s.dry, k);
            u->mix = uf_to(u->mix, to->mix, k); u->out = uf_to(u->out, to->out, k);
        }
        const int r = 2 * c;
        uf_up(&d->s.up, v, y, c);
        /* a clipper's output is half a sample late; so is the clean path that joins it */
        const float mix = 0.5f * d->cur.mix;
        const bool path = m->dry >= 0 || m->gain[0].mix != 0.0f;
        if (m->dry >= 0) { memcpy(clean, y, (size_t)r * sizeof *y); uf_filter(&d->s.dry, &d->cur.dry, clean, r); }
        else if (path) { float l = d->s.last; for (int i = 0; i < r; i++) { const float u = y[i]; clean[i] = mix * (u + l); l = u; } d->s.last = l; }
        uf_tube1(&d->s.pre, &d->cur.pre, T, y, r);
        if (m->mid >= 0) uf_tube1(&d->s.mid, &d->cur.mid, T, y, r);
        if (path) for (int i = 0; i < r; i++) y[i] += clean[i];
        uf_down(&d->s.down, y, v, c);
        post(&d->s.post, &d->cur.post, v, c, g0, (d->cur.out - g0) / (float)c);
    }
    if (!uf_tidy((float *)&d->s, FLOATS(d->s))) { reset(d); memset(x, 0, (size_t)n * sizeof *x); return; }                                      /* NaN, infinity or nonsense came in */
    if (fade) {
        float o = uf_max(on0, 0.0f), u = mu0; const float i = 1.0f / (float)n, d1 = (uf_max(d->on, 0.0f) - o) * i, d2 = (d->mute - u) * i;
        for (int j = 0; j < n; j++) { o += d1; u += d2; x[j] = (1.0f - o) * dry[j] + o * u * x[j]; }
    }
}
