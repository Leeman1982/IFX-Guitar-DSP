#include "uf_front.h"
#include <string.h>
const char *const UF_DRIVE_NAME[] = { "D1", "D2", "D3", "D4", "D5", "D6", "D7", "D8" };
const char *const UF_AMP_NAME[] = { "A1", "A2", "A3", "A4", "A5", "A6", "A7", "A8", "A9", "A10", "A11", "A12" };
const char *const UF_CAB_NAME[] = { "C1", "C2", "C3", "C4", "C5", "C6", "C7", "C8" };
void uf_gate_init(uf_gate *g) { g->on = false; }
void uf_gate_set(uf_gate *g, bool on, float dB, float release) { g->on = on; (void)dB; (void)release; }
void uf_gate_run(uf_gate *g, const float *key, float *x, int n) { (void)g; (void)key; (void)x; (void)n; }
void uf_drive_init(uf_drive *d) { d->on = false; }
void uf_drive_set(uf_drive *d, bool on, int type, float gain, float tone, float level) { d->on = on; (void)type; (void)gain; (void)tone; (void)level; }
void uf_drive_run(uf_drive *d, float *x, int n) { (void)d; (void)x; (void)n; }
void uf_amp_init(uf_amp *a) { a->on = false; }
void uf_amp_set(uf_amp *a, bool on, int type, const uf_amp_knobs *k) { a->on = on; (void)type; (void)k; }
void uf_amp_run(uf_amp *a, float *x, int n) { (void)a; (void)x; (void)n; }
void uf_cab_init(uf_cab *c) { memset(c, 0, sizeof *c); }
void uf_cab_set(uf_cab *c, bool on, int type, float lo, float hi) { c->on = on; (void)type; (void)lo; (void)hi; }
void uf_cab_run(uf_cab *c, const float *in, float *out, int n) { for (int i = 0; i < n; i++) { c->z += 0.4f * (in[i] - c->z); out[i] = c->on ? c->z : in[i]; } }
const char *uf_cab_user_name(int slot) { (void)slot; return 0; }
void uf_tuner_init(uf_tuner *t) { t->x = 0; }
void uf_tuner_feed(uf_tuner *t, const float *x, int n) { (void)t; (void)x; (void)n; }
float uf_tuner_hz(uf_tuner *t) { (void)t; return 0.0f; }
