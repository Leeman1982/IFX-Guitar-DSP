#ifndef CL_VERB_H
#define CL_VERB_H
/* Stereo reverbs at fs/2.  Tank: J. Dattorro, "Effect Design Part 1", JAES 1997. */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#define CL_VERB_POOL 23000u
enum { CL_PLATE, CL_HALL, CL_ROOM, CL_NONLIN, CL_VERBS };
typedef struct { uint16_t off, len, idx; } cl_line;
typedef struct {
    int16_t pool[CL_VERB_POOL];
    volatile uint8_t type;
    volatile float seconds, toneHz, preMs; /* decay time; treble damping; pre-delay */
    uint8_t cur;
    cl_line pre, in[4], ap1[2], d1[2], ap2[2], d2[2];
    uint16_t tap[2][7];
    float nom[2], exc, ph, lp[2], mute, decay, damp, gate;
    uint16_t preNow;
} cl_verb;
void cl_verb_init(cl_verb *v);
void cl_verb_clear(cl_verb *v);
void cl_verb_run(cl_verb *v, const float *in, float *l, float *r);      /* 8 samples */
#ifdef __cplusplus
}
#endif
#endif
