/* Runs the Chorus Factory on an emulated STM32F405 (see m4.py).  Uses the real
 * startup code and linker script; talks to the host by semihosting only. */
#include "chorus_factory.h"
#include <math.h>
static int sh(int op, const void *arg) {
    register int r0 __asm("r0") = op; register const void *r1 __asm("r1") = arg;
    __asm volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory"); return r0;
}
static ChorusFactory cf;
static float in[64], L[64], R[64];
uint32_t SystemCoreClock = 168000000u;
__attribute__((noinline, used)) void mark_begin(int id) { __asm volatile("" :: "r"(id)); }
__attribute__((noinline, used)) void mark_end(int id)   { __asm volatile("" :: "r"(id)); }

#define SYST_CSR (*(volatile uint32_t *)0xE000E010u)
#define SYST_RVR (*(volatile uint32_t *)0xE000E014u)
#define SYST_CVR (*(volatile uint32_t *)0xE000E018u)
static void report(uint32_t v) {            /* hex + newline on the semihosting console */
    char t[8];
    for (int i = 5; i >= 0; i--, v >>= 4) t[i] = "0123456789abcdef"[v & 15u];
    t[6] = '\n'; t[7] = 0;
    sh(4, t);
}

int main(void) {
    SYST_RVR = 0xFFFFFFu; SYST_CVR = 0; SYST_CSR = 5;
    struct { const char *p; int mode, len; } o = { UNIT_FILE, 5 /* wb */, sizeof(UNIT_FILE) - 1 };
    int fh = sh(1, &o);
    CF_Init(&cf);
    for (int m = 0; m < CF_UNITS[CF_UNIT].modes; m++) {
        CF_Select(&cf, CF_UNIT, (uint8_t)m); CF_Service(&cf);
        for (int k = 0; k < CF_KNOBS; k++) CF_SetKnob(&cf, k, k == CF_DEPTH && DEPTH >= 0 ? DEPTH : CF_UNITS[CF_UNIT].mode[m].knob[k]);
        for (int b = 0, n = 0; b < 40; b++) {
            for (int i = 0; i < 64; i++, n++) in[i] = 0.3f * sinf(0.0327f * (float)(n % 2048));
            uint32_t t0 = SYST_CVR;
            if (b >= 38) mark_begin(m);
            CF_Process(&cf, in, L, R, 64);
            if (b >= 38) mark_end(m);
            if (b == 39) report((t0 - SYST_CVR) & 0xFFFFFFu);
            struct { int h; const void *p; int n; } w = { fh, L, sizeof L }; sh(5, &w);
            w.p = R; sh(5, &w);
        }
    }
    int h = fh; sh(2, &h);
    sh(0x18, (void *)0x20026);          /* ADP_Stopped_ApplicationExit */
    for (;;) { }
}
