#ifndef UF_UTIL_H
#define UF_UTIL_H
/* Helpers of the stereo half.  Include this first: on the Cortex-M4 a fused multiply-add
 * takes 3 cycles, a multiply and an add 2, and the PC tests then give the same audio. */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize ("-ffp-contract=off", "unroll-loops")
#endif
#include "../clean_factory/cl_util.h"
#include <stdint.h>
#include <stdbool.h>
#if defined(__ARM_FEATURE_SAT) && __ARM_FEATURE_SAT
#include <arm_acle.h>
#endif

static inline float uf_lerp(float a, float b, float x) { return a + x * (b - a); }
/* sin(2 pi ph), ph in [0, 1); error below 2e-4 */
static inline float uf_sin(float ph) {
    float x = ph * 6.28318531f - 3.14159265f;
    if (x > 1.57079633f) x = 3.14159265f - x;
    if (x < -1.57079633f) x = -3.14159265f - x;
    const float q = x * x;
    return -x * (1.0f + q * (-0.16666667f + q * (0.0083333f - q * 0.00019841f)));
}
static inline float uf_wrap(float ph) { return ph - (float)(int32_t)ph; }        /* ph >= 0 */
static inline float uf_tri(float ph) { return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph; }
/* towards the goal in equal steps */
static inline float uf_ramp(float x, float goal, float step) {
    return x < goal ? (x + step > goal ? goal : x + step) : (x - step < goal ? goal : x - step);
}
/* newlib-nano's memset goes byte by byte */
static inline void uf_zero(void *p, uint32_t bytes) {
    uint32_t *w = (uint32_t *)p, *e = w + bytes / 4u;
    while (w < e) { *w++ = 0; __asm volatile("" ::: "memory"); }
}
static inline int16_t uf_s16(float x) {                 /* truncates: repeats die out completely */
#if defined(__ARM_FEATURE_SAT) && __ARM_FEATURE_SAT
    return (int16_t)__ssat((int32_t)x, 16);
#else
    return (int16_t)(x > 32767.0f ? 32767.0f : x < -32768.0f ? -32768.0f : x);
#endif
}
static inline int16_t uf_s16r(float x) {                /* rounds: a frozen loop must not lose level */
#if defined(__ARM_FEATURE_SAT) && __ARM_FEATURE_SAT
    return (int16_t)__ssat((int32_t)(x + 32768.5f) - 32768, 16);
#else
    x = x > 32767.0f ? 32767.0f : x < -32768.0f ? -32768.0f : x;
    return (int16_t)((int32_t)(x + 32768.5f) - 32768);
#endif
}
#endif
