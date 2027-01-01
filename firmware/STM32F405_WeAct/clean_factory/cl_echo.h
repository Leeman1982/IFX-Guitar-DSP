#ifndef CL_ECHO_H
#define CL_ECHO_H
/* 80s delays at fs/2: one int16 line, 1.2 s. */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#define CL_ECHO_LEN 28800u
enum { CL_DD2, CL_SDE3000, CL_DM2, CL_PINGPONG, CL_DUAL, CL_ECHOES };
typedef struct {
    int16_t line[CL_ECHO_LEN];
    volatile uint8_t type;
    volatile float ms, fb, mod;            /* ms, 0..0.95, 0..1 */
    uint8_t cur;
    uint32_t w;
    float t, k, m, ph, env, hp, mute;
    float lp[2][2];
} cl_echo;
float cl_echo_max_ms(uint8_t type);
void  cl_echo_init(cl_echo *e);
void  cl_echo_clear(cl_echo *e);
void  cl_echo_run(cl_echo *e, const float *in, float *l, float *r, int n);
#ifdef __cplusplus
}
#endif
#endif
