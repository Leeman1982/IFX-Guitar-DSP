#ifndef UF_FRONT_TABLES_H
#define UF_FRONT_TABLES_H
/* Declarations for the generated uf_front_tables*.c.  Private to uf_*.c. */
#include "uf_front.h"
#include "uf_front_dsp.h"
enum { UF_CAB_COUNT = 8, UF_AMP_COUNT = 12, UF_DRIVE_COUNT = 8, UF_NET_POS = 17 };
extern const uf_ir UF_CAB_IR[UF_CAB_COUNT];
extern const float UF_TW64[7 * 8 * 2], UF_TW128[32 * 2];

typedef struct {
    uint8_t stages, early, log[3], power;       /* early: tone stack behind the first stage; log: taper of treble, bass, middle */
    struct { uint8_t curve, pos; uint16_t net; } st[4];    /* net: first row in UF_AMP_NET, one per gain position */
    float scale;                                /* of the power stage's table */
    struct { float nfb, w, k; } pres;           /* presence by feedback (loop gain k above w rad/s), a cut control (0), or a treble lift and cut (2) */
    float sag, v, res, hf;                      /* supply drop at full power, 1/peak plate volts, speaker resonance and treble rise */
    float stack[27][8];                         /* tone stack polynomials at knob positions 0, 1/2, 1: [middle][bass][treble] */
} uf_amp_model;
extern const uf_amp_model UF_AMP[UF_AMP_COUNT];
extern const uf_curve UF_AMP_CURVE[];
extern const float UF_AMP_NET[][7], UF_AMP_TRIM[UF_AMP_COUNT];

typedef struct {
    int16_t pre, mid, dry, post, swap;          /* rows in UF_DRIVE_NET, -1: not there; swap: the tone knob moves pre */
    struct { float in, mix, out; } gain[UF_NET_POS];
} uf_drive_model;
extern const uf_drive_model UF_DRIVE[UF_DRIVE_COUNT];
extern const uf_curve UF_DRIVE_CURVE[UF_DRIVE_COUNT];
extern const float UF_DRIVE_NET[][7], UF_DRIVE_TRIM[UF_DRIVE_COUNT];
#endif
