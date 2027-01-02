#ifndef UF_FRONT_H
#define UF_FRONT_H
/* The guitar side, all mono, 48 kHz, blocks of up to 64 (a multiple of 16), in place.
 * *_set functions run in the main loop while *_run interrupts them: new settings are
 * prepared aside and swapped in whole.  Knobs are 0..1. */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "uf_front_state.h"            /* uf_gate, uf_drive, uf_amp, uf_cab, uf_tuner */
extern const char *const UF_DRIVE_NAME[], *const UF_AMP_NAME[], *const UF_CAB_NAME[];

void  uf_gate_init(uf_gate *g);   void uf_gate_set(uf_gate *g, bool on, float dB, float release);
/* the gate listens to the clean input and acts before the amp: key = input, x = signal to gate */
void  uf_gate_run(uf_gate *g, const float *key, float *x, int n);

void  uf_drive_init(uf_drive *d); void uf_drive_set(uf_drive *d, bool on, int type, float gain, float tone, float level);
void  uf_drive_run(uf_drive *d, float *x, int n);

typedef struct { float gain, bass, mid, treble, presence, master, level; } uf_amp_knobs;
void  uf_amp_init(uf_amp *a);     void uf_amp_set(uf_amp *a, bool on, int type, const uf_amp_knobs *k);
void  uf_amp_run(uf_amp *a, float *x, int n);

/* Convolution with a 1024-sample response: uniform partitions of 64, spectra read straight from flash. */
void  uf_cab_init(uf_cab *c);     void uf_cab_set(uf_cab *c, bool on, int type, float loCutHz, float hiCutHz);   /* Hz 0 = off */
void  uf_cab_run(uf_cab *c, const float *in, float *out, int n);          /* n = 64 exactly */
const char *uf_cab_user_name(int slot);                                   /* NULL: slot empty or damaged */

void  uf_tuner_init(uf_tuner *t);
void  uf_tuner_feed(uf_tuner *t, const float *x, int n);                  /* audio interrupt */
float uf_tuner_hz(uf_tuner *t);                                           /* main loop: does the slow part, 2 ms at most per call */
#ifdef __cplusplus
}
#endif

/* User cabinets: one UF2 file writes this at UF_USER_IR_ADDR (flash sector 10, 128 KB), made by
 * tools/ir_loader/ir-loader.html.  Little endian. */
#define UF_USER_IR_ADDR  0x080C0000u
#define UF_USER_IR_MAGIC 0x31424143u   /* "CAB1" */
#define UF_IR_LEN 1024
#define UF_IR_PARTS 16
/* One response = 16 partitions.  Each: 64 samples of it plus 64 zeros, 128-point DFT without scaling,
 * bins 0..64 as re, im.  The factory cabs use the same layout. */
typedef struct { float bin[UF_IR_PARTS][130]; } uf_ir;
typedef struct {
    uint32_t magic, count;             /* count: 1..4 */
    struct { char name[12]; uint32_t sum; } slot[4];       /* name: 0-terminated; sum: FNV-1a over the words of ir[slot] */
    uint32_t pad[6];                   /* header is 96 bytes */
    uf_ir ir[4];                       /* 48 kHz, level matched by the loader page */
} uf_user_irs;
#endif
