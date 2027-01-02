/* Runs the guitar side on an emulated STM32F405 (see cpu.py). */
#include "uf_front.h"
#include <math.h>
static int sh(int op, const void *arg) {
    register int r0 __asm("r0") = op; register const void *r1 __asm("r1") = arg;
    __asm volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory"); return r0;
}
static uf_gate gate; static uf_drive drv; static uf_amp amp; static uf_tuner tun;
__attribute__((section(".sram"))) static uf_cab cab;
static float in[64], x[64];
uint32_t SystemCoreClock = 168000000u;
__attribute__((noipa, used)) void mark_begin(int id) { __asm volatile("" :: "r"(id)); }
__attribute__((noipa, used)) void mark_end(int id)   { __asm volatile("" :: "r"(id)); }
#define SYST ((volatile uint32_t *)0xE000E010u)
static void report(uint32_t v) {
    char t[8];
    for (int i = 5; i >= 0; i--, v >>= 4) t[i] = "0123456789abcdef"[v & 15u];
    t[6] = '\n'; t[7] = 0; sh(4, t);
}
#ifndef BLOCKS
#define BLOCKS 120
#endif
int main(void) {
    SYST[1] = 0xFFFFFFu; SYST[2] = 0; SYST[0] = 5;
    struct { const char *p; int mode, len; } o = { UNIT_FILE, 5, sizeof(UNIT_FILE) - 1 };
    const int fh = sh(1, &o);
    uf_gate_init(&gate); uf_drive_init(&drv); uf_amp_init(&amp); uf_cab_init(&cab); uf_tuner_init(&tun);
    const uf_amp_knobs k = KNOBS; (void)k; (void)tun;
    SETUP;
    for (int b = 0, n = 0; b < BLOCKS; b++) {
        for (int i = 0; i < 64; i++, n++) x[i] = in[i] = 0.3f * sinf(0.0327f * (float)(n % 2048));
        const uint32_t t0 = SYST[2];
        if (b >= BLOCKS - 2) mark_begin(0);
        if (WHICH & 1) uf_gate_run(&gate, in, x, 64);
        if (WHICH & 2) uf_drive_run(&drv, x, 64);
        if (WHICH & 4) uf_amp_run(&amp, x, 64);
        if (WHICH & 8) uf_cab_run(&cab, x, x, 64);
        if (WHICH & 16) uf_tuner_feed(&tun, in, 64);
        if (b >= BLOCKS - 2) mark_end(0);
        if (b == BLOCKS - 1) report((t0 - SYST[2]) & 0xFFFFFFu);
        struct { int h; const void *p; int n; } w = { fh, x, sizeof x }; sh(5, &w);
    }
    int h = fh; sh(2, &h);
    sh(0x18, (void *)0x20026);
    for (;;) { }
}
