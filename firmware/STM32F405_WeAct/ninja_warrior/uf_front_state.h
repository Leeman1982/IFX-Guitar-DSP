#ifndef UF_FRONT_STATE_H
#define UF_FRONT_STATE_H
/* State of the guitar side (see uf_front.h). */
#include <stdint.h>
#include <stdbool.h>
/* A static curve, straight within a cell: integral F(x) = A + B x + C x^2, value B + 2 C x; x counts cells
 * from the idle point, where F and the value are 0 and so most exact.  One cell is one line of the flash. */
enum { UF_CELL_BITS = 7, UF_CELLS = 1 << UF_CELL_BITS };
typedef struct __attribute__((aligned(16))) { float A, B, C; } uf_cellf;
/* offset: idle position; grid: position where grid current starts; charge, leak: bias shift per two samples */
typedef struct { const uf_cellf *cell; float scale, offset, grid, charge, leak; } uf_curve;
typedef struct { float a[3], c[3], d; } uf_stage_c;
typedef struct { float s[3], bias, pos, F; } uf_stage_s;

typedef struct { float gain; int hold; volatile float open, fall; volatile bool on; } uf_gate;
typedef struct { float s0, s1, s2, s3, s4, odd; } uf_half; /* half-band all-passes */
/* everything that glides when a knob moves: floats only */
typedef struct { uf_stage_c pre, mid, dry, post; float mix, out; } uf_drive_c;
typedef struct {
    uf_drive_c cur, goal, next;                 /* in use; where it glides to; written by the main loop */
    struct { uf_stage_s pre, mid, dry, post; uf_half up, down; float last; } s;
    float on, mute;
    int type, want, glide;
    bool enable, want_on;
    volatile bool ready;
} uf_drive;
typedef struct { uf_stage_c st[4], pa, tone; float h0, h1, a, out; } uf_amp_c;
typedef struct {
    uf_amp_c cur, goal, next;                   /* in use; where it glides to; written by the main loop */
    struct { uf_stage_s st[4], pa, tone; uf_half up, down; float shelf, sag, rail, lp[3]; } s;
    float res[5], rise[3];                      /* speaker: resonance, treble */
    float on, mute;
    int type, want, glide;
    bool enable, want_on;
    volatile bool ready;
} uf_amp;

typedef struct { const void *ir; bool on; uint8_t parts[17]; float lo, hi; } uf_cab_sel;   /* ir: a uf_ir; parts: partitions used, per 4 bins */
typedef struct {
    float fdl[16][130];                /* spectra of the last 16 input blocks */
    float prev[64], z[4], lo, hi, fade;
    uf_cab_sel cur, old, next;
    uint8_t w;
    int type;
    volatile bool ready;
} uf_cab;
enum { UF_TUNE_N = 768, UF_TUNE_LAGS = 112 };     /* samples at fs/8; 112: a period of 53 Hz */
typedef struct {
    int16_t x[UF_TUNE_N];
    float nsdf[UF_TUNE_LAGS], z[4], hz, last;
    int lag, lost;
    volatile int fill;                          /* the interrupt fills up to UF_TUNE_N, then the main loop owns x */
    int phase;
} uf_tuner;
#endif
