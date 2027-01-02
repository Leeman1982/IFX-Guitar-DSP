/* Runs Ultimate Factory on an emulated STM32F405 (see cpu.py). */
#include "ultimate.h"
#include <math.h>
static int sh(int op, const void *arg) {
    register int r0 __asm("r0") = op; register const void *r1 __asm("r1") = arg;
    __asm volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory"); return r0;
}
static UltimateFactory uf;
__attribute__((section(".sram"))) static uf_echo echo;
__attribute__((section(".sram"))) static uf_verb verb;
__attribute__((section(".sram"))) static uf_cab cab;
static float in[64], L[64], R[64];
uint32_t SystemCoreClock = 168000000u;
__attribute__((noipa, used)) void mark_begin(int id) { __asm volatile("" :: "r"(id)); }
__attribute__((noipa, used)) void mark_end(int id)   { __asm volatile("" :: "r"(id)); }
#define SYST ((volatile uint32_t *)0xE000E010u)
static void report(uint32_t v) {
    char t[8];
    for (int i = 5; i >= 0; i--, v >>= 4) t[i] = "0123456789abcdef"[v & 15u];
    t[6] = '\n'; t[7] = 0; sh(4, t);
}
#ifndef OUT
#define OUT 0
#endif
static const uint16_t SETUP[][2] = { PARAMS };
int main(void) {
    SYST[1] = 0xFFFFFFu; SYST[2] = 0; SYST[0] = 5;
    struct { const char *p; int mode, len; } o = { UNIT_FILE, 5, sizeof(UNIT_FILE) - 1 };
    const int fh = sh(1, &o);
    UF_Init(&uf, &echo, &verb, &cab);
#ifdef CASE
    UF_Load(&uf, UF_PRESET[CASE].p);
#endif
    for (unsigned i = 0; i < sizeof SETUP / sizeof *SETUP; i++) UF_Set(&uf, SETUP[i][0], SETUP[i][1]);
    UF_SetOut(&uf, OUT);
#ifdef FREEZE
    bool held = false;
#endif
    /* 120 blocks: switching, clearing and fading are over by then; the last two are measured */
    for (int b = 0, n = 0; b < 120; b++) {
        UF_Service(&uf);
#ifdef FREEZE
        if (b == 60 && !held) { UF_SetFreeze(&uf, true); held = true; }
#endif
#ifdef CABSWAP
        if (b == 116) UF_Set(&uf, P_CAB_TYPE, CABSWAP);     /* measured blocks are inside the crossfade: two cabinets at once */
#endif
        for (int i = 0; i < 64; i++, n++) in[i] = 0.3f * sinf(0.0327f * (float)(n % 2048));
        const uint32_t t0 = SYST[2];
        if (b >= 118) mark_begin(0);
        UF_Process(&uf, in, L, R, 64);
        if (b >= 118) mark_end(0);
        if (b == 119) report((t0 - SYST[2]) & 0xFFFFFFu);
        struct { int h; const void *p; int n; } w = { fh, L, sizeof L }; sh(5, &w);
        w.p = R; sh(5, &w);
    }
    int h = fh; sh(2, &h);
    sh(0x18, (void *)0x20026);
    for (;;) { }
}
