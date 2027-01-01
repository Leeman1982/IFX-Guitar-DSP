#ifndef CL_UTIL_H
#define CL_UTIL_H
#include <math.h>
#define CL_FS   47991.07f              /* PLLI2S: see ../bsp/audio */
#define CL_FS2  (0.5f * CL_FS)         /* echo and reverb          */
/* fminf/fmaxf are library calls on the Cortex-M4 */
static inline float cl_min(float a, float b) { return a < b ? a : b; }
static inline float cl_max(float a, float b) { return a > b ? a : b; }
static inline float cl_clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static inline float cl_db(float dB) { return expf(0.11512925f * dB); }
/* tanh, error below 0.03 */
static inline float cl_tanh(float x) {
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
#endif
