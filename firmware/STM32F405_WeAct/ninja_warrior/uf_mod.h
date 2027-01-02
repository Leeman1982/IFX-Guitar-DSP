#ifndef UF_MOD_H
#define UF_MOD_H
/* Twelve modulation units, mono in, stereo out. */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { UF_CE1, UF_CE2, UF_DIMD, UF_TRISTEREO, UF_SCF, UF_UNIVIBE, UF_FLANGER, UF_PHASE90, UF_SMALLSTONE,
       UF_OPTO, UF_HARMONIC, UF_ROTARY, UF_MOD_COUNT };
#define UF_RING 1024u                   /* 21 ms at 48 kHz */
typedef struct { float b[5], a[5], z[5]; } uf_bbdf;             /* BBD filter: one real pole and two pairs, in parallel */
typedef struct { float z1, z2; } uf_bq;
typedef struct {
    /* set by the main loop, single words */
    volatile uint8_t type;
    volatile bool    on;
    volatile float   knob[3];           /* rate, depth, mix: 0..1 */
    /* audio side */
    uint8_t cur;
    bool  primed; uint8_t warm;
    float fade, k[3], rateKnob, hz;
    float ph, ph2, fb, env, envw[2], lamp;
    uf_bbdf in, out[2];
    uf_bq eq[12];
    float d[4], c[8], g[4];             /* last block's delays, coefficients and gains */
    float ap[2][4], spin[2], lp[4];
    uint32_t w;
    float ring[UF_RING + 4];            /* [1 .. UF_RING] plus copies, so that four in a row never wrap */
} uf_mod;
extern const char *const UF_MOD_NAME[UF_MOD_COUNT];
void  uf_mod_init(uf_mod *m);
/* mono: what one amplifier should get; left + right would cancel several of these */
void  uf_mod_run(uf_mod *m, const float *in, float *l, float *r, float *mono, int n);   /* n: multiple of 16 */
float uf_mod_hz(int type, float knob);
void  uf_mod_stock(int type, uint16_t knob[3]);
#ifdef __cplusplus
}
#endif
#endif
