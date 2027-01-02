#ifndef UF_ECHO_H
#define UF_ECHO_H
/* Seven delays at fs/2 on one int16 line of 1.2 s. */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#define UF_ECHO_LEN 28800u
enum { UF_DD2, UF_SDE3000, UF_DM2, UF_PINGPONG, UF_DUAL, UF_TAPE, UF_REVERSE, UF_ECHO_COUNT };
typedef struct {
    int16_t line[UF_ECHO_LEN + 4];      /* [1 .. LEN] plus copies, so that four in a row never wrap */
    volatile uint8_t type;
    volatile float ms, fb, mod;         /* ms, 0..0.95, 0..1 */
    volatile bool freeze;               /* repeat what is in the line, for ever */
    volatile bool restart;              /* fade out and begin empty */
    uint8_t cur;
    bool begun;
    uint32_t w, filled;                 /* filled: samples written since the start; older ones are not played */
    float t, k, m, md, ph, ph2, env, hp, mute, fz, drift, rnd;
    float lp[2][2], bump[2], head[2];
    uint32_t rng;
} uf_echo;
extern const char *const UF_ECHO_NAME[UF_ECHO_COUNT];
float uf_echo_max_ms(int type);
void  uf_echo_init(uf_echo *e);
void  uf_echo_run(uf_echo *e, const float *in, float *l, float *r, int n);        /* n: multiple of 8 */
#ifdef __cplusplus
}
#endif
#endif
