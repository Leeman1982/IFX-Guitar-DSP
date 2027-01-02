/* Host access to the guitar side for the scripts here (compiled as a shared library). */
#include "uf_front.h"
#include "uf_front_dsp.h"
#include <string.h>
static uf_gate gate; static uf_drive drv; static uf_amp amp; static uf_cab cab; static uf_tuner tun;
extern const uf_user_irs *uf_user_ir_host;
void t_init(void) { uf_gate_init(&gate); uf_drive_init(&drv); uf_amp_init(&amp); uf_cab_init(&cab); uf_tuner_init(&tun); }
void t_gate(int on, float dB, float rel) { uf_gate_set(&gate, on, dB, rel); }
void t_drive(int on, int type, float g, float t, float l) { uf_drive_set(&drv, on, type, g, t, l); }
void t_amp(int on, int type, const float *k) { uf_amp_knobs q; memcpy(&q, k, sizeof q); uf_amp_set(&amp, on, type, &q); }
void t_cab(int on, int type, float lo, float hi) { uf_cab_set(&cab, on, type, lo, hi); }
void t_user(const void *p) { uf_user_ir_host = p; }
const char *t_user_name(int s) { return uf_cab_user_name(s); }
/* which: 1 gate, 2 drive, 4 amp, 8 cab */
void t_run(int which, const float *in, float *out, int n, int block) {
    float x[64];
    for (int i = 0; i + block <= n; i += block) {
        memcpy(x, in + i, sizeof(float) * (size_t)block);
        if (which & 1) uf_gate_run(&gate, in + i, x, block);
        if (which & 2) uf_drive_run(&drv, x, block);
        if (which & 4) uf_amp_run(&amp, x, block);
        if (which & 8) uf_cab_run(&cab, x, x, block);
        memcpy(out + i, x, sizeof(float) * (size_t)block);
    }
}
float t_tuner(const float *x, int n, float *all, int calls) {       /* fed in blocks of 64, Hz after each `calls` blocks */
    float hz = 0; int k = 0;
    uf_tuner_init(&tun);
    for (int i = 0, b = 0; i + 64 <= n; i += 64, b++) {
        uf_tuner_feed(&tun, x + i, 64); hz = uf_tuner_hz(&tun);
        if (all && b % calls == 0) all[k++] = hz;
    }
    return hz;
}
void t_stack(float *c) { const uf_amp_c *n = &amp.next; memcpy(c, n->tone.a[0] != 0.0f ? &n->tone : &n->pa, 7 * sizeof *c); }          /* tone stack as set */
int t_size(int i) { const int s[] = { sizeof gate, sizeof drv, sizeof amp, sizeof cab, sizeof tun }; return s[i]; }
const char *t_name(int what, int i) { return what == 0 ? UF_DRIVE_NAME[i] : what == 1 ? UF_AMP_NAME[i] : UF_CAB_NAME[i]; }
