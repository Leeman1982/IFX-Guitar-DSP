#ifndef UF_VERB_H
#define UF_VERB_H
/* Six stereo reverbs at fs/2. */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#define UF_VERB_POOL 25000u
#define UF_SPRING_AP 80
#define UF_SPRING_LEN 704
enum { UF_PLATE, UF_HALL, UF_ROOM, UF_NONLIN, UF_SPRING, UF_SHIMMER, UF_VERB_COUNT };
typedef struct { uint16_t off, len, idx; } uf_line;
typedef struct {                        /* one spring at fs/6, kept in the pool */
    float ap[UF_SPRING_AP + 1], line[UF_SPRING_LEN], lp, out;
    uint32_t w;
} uf_spring;
typedef struct {
    union { int16_t pool[UF_VERB_POOL]; uint32_t words[UF_VERB_POOL / 2]; struct { int16_t pre[4400]; uf_spring s[2]; } sp; };
    volatile uint8_t type;
    volatile float seconds, toneHz, preMs;
    volatile bool freeze;               /* hold the tail, for ever */
    volatile bool restart;
    uint8_t cur;
    uf_line pre, in[4], ap1[2], d1[2], ap2[2], d2[2], grain;
    uint16_t tap[2][7];
    float nom[2], exc, ph, lp[2], mute, decay, goal, secDone, damp, dampGoal, toneDone, gate, open, fz, mod[2];
    float q[3][4], hp[2];               /* spring: resampling filters, low cut */
    uint8_t third;
    int32_t heads;
    uint32_t wipe;                      /* words of the pool still to clear */
    uint16_t preNow;
} uf_verb;
extern const char *const UF_VERB_NAME[UF_VERB_COUNT];
void uf_verb_init(uf_verb *v);
void uf_verb_run(uf_verb *v, const float *in, float *l, float *r);      /* 8 samples */
#ifdef __cplusplus
}
#endif
#endif
