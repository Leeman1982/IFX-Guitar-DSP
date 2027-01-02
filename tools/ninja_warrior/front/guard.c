/* Regression test, built with -fsanitize=address,undefined by test.py: knobs, types and switches move at random
 * while blocks of random size run.  The buffer is surrounded by guard values. */
#include "uf_front.h"
#include "uf_front_dsp.h"
#include <stdio.h>
#include <stdlib.h>
const extern uf_user_irs *uf_user_ir_host;
static float r1(void) { return (float)rand() / (float)RAND_MAX; }
int main(void) {
    static uf_gate g; static uf_drive d; static uf_amp a; static uf_cab c; static uf_tuner t;
    uf_gate_init(&g); uf_drive_init(&d); uf_amp_init(&a); uf_cab_init(&c); uf_tuner_init(&t);
    int bad = 0; float peak = 0;
    srand(1);
    for (int b = 0; b < 60000; b++) {
        float buf[16 + 64 + 64], key[64]; const int n = 16 * (1 + rand() % 4);
        for (int i = 0; i < 144; i++) buf[i] = 12345.0f;
        for (int i = 0; i < n; i++) key[i] = buf[16 + i] = 0.5f * sinf(0.03f * (float)(b * 64 + i));
        if (rand() % 40 == 0) uf_drive_set(&d, rand() % 5 != 0, rand() % 3 ? d.want : rand() % 8, r1(), r1(), r1());
        if (rand() % 40 == 0) { uf_amp_knobs k = { r1(), r1(), r1(), r1(), r1(), r1(), r1() }; uf_amp_set(&a, rand() % 5 != 0, rand() % 3 ? a.want : rand() % 12, &k); }
        if (rand() % 40 == 0) uf_cab_set(&c, rand() % 4 != 0, rand() % 13, rand() % 2 ? 300.0f * r1() : 0.0f, rand() % 2 ? 2000.0f + 9000.0f * r1() : 0.0f);
        if (rand() % 40 == 0) uf_gate_set(&g, rand() % 4 != 0, -80.0f + 60.0f * r1(), r1());
        float *x = buf + 16;
        if (rand() % 3000 == 0) x[rand() % n] = rand() % 2 ? NAN : INFINITY;
        uf_gate_run(&g, key, x, n); uf_drive_run(&d, x, n); uf_amp_run(&a, x, n);
        if (n == 64) uf_cab_run(&c, x, x, 64);
        uf_tuner_feed(&t, key, n); uf_tuner_hz(&t);
        for (int i = 0; i < 16; i++) bad += buf[i] != 12345.0f;
        for (int i = 16 + n; i < 144; i++) bad += buf[i] != 12345.0f;
        for (int i = 0; i < n; i++) { const float v = fabsf(x[i]); if (!(v < 1e4f)) bad++; else if (v > peak) peak = v; }
    }
    printf("%d %.2f\n", bad, (double)peak);
    return bad != 0;
}
