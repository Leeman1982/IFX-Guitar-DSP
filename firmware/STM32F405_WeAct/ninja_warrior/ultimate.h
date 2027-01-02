#ifndef ULTIMATE_H
#define ULTIMATE_H
/*
 * Ultimate Factory: gate > comp > drive > amp > cab > modulation > delay > reverb.
 * Mono in, stereo out, 48 kHz, for the STM32F405 (168 MHz, 64 KB CCM + 128 KB SRAM).
 *
 *   UF_Init(&uf, &echo, &verb, &cab);
 *   UF_Set(&uf, P_GAIN, 120);        main loop: any parameter, any time
 *   UF_Service(&uf);                 main loop, often (computes filters, runs the tuner)
 *   UF_Process(&uf, in, l, r, 64);   audio interrupt
 */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Knobs are 0..200.  Delay time and pre-delay are ms, decay is 0.1 s. */
enum { P_GATE_ON, P_GATE_THR, P_GATE_REL,
       P_CMP_ON, P_CMP_TYPE, P_CMP_AMT, P_CMP_LVL,
       P_DRV_ON, P_DRV_TYPE, P_DRV_GAIN, P_DRV_TONE, P_DRV_LVL,
       P_AMP_ON, P_AMP_TYPE, P_GAIN, P_BASS, P_MID, P_TREBLE, P_PRESENCE, P_MASTER, P_AMP_LVL,
       P_CAB_ON, P_CAB_TYPE, P_CAB_LOCUT, P_CAB_HICUT,
       P_MOD_ON, P_MOD_TYPE, P_MOD_RATE, P_MOD_DEPTH, P_MOD_MIX,
       P_DLY_ON, P_DLY_TYPE, P_DLY_MS, P_DLY_NOTE, P_DLY_FB, P_DLY_MOD, P_DLY_MIX,
       P_REV_ON, P_REV_TYPE, P_REV_DECAY, P_REV_TONE, P_REV_PRE, P_REV_MIX, P_COUNT };
typedef struct { uint16_t min, max, step; } uf_range;
extern const uf_range UF_RANGE[P_COUNT];

enum { UF_COMPS = 3, UF_DRIVES = 8, UF_AMPS = 12, UF_CABS = 8, UF_USER_CABS = 4, UF_MODS = 12, UF_ECHOES = 7, UF_VERBS = 6, UF_PRESETS = 16 };
/* Names: 11 characters at most (the OLED line is 21 wide).  Cab types UF_CABS and up are the user's own. */
const char *UF_CompName(int i);  const char *UF_DriveName(int i); const char *UF_AmpName(int i);  const char *UF_CabName(int i);
const char *UF_ModName(int i);   const char *UF_EchoName(int i);  const char *UF_VerbName(int i);
int UF_CabCount(void);                 /* UF_CABS + the user cabs found in flash */
typedef struct { const char *name; uint16_t p[P_COUNT]; } uf_preset;
extern const uf_preset UF_PRESET[UF_PRESETS];

enum { UF_OUT_STEREO,                  /* both sides with cabinet                                    */
       UF_OUT_MONO,                    /* the same mono signal on both, chorus not cancelled         */
       UF_OUT_SPLIT,                   /* left: mono with cabinet (desk), right: mono without (amp)  */
       UF_OUT_NOCAB,                   /* stereo without cabinet: two real amps                      */
       UF_OUTS };

#include "uf_engine.h"                 /* struct UltimateFactory: uint16_t p[P_COUNT], DSP state */

void  UF_Init(UltimateFactory *f, uf_echo *echo, uf_verb *verb, uf_cab *cab);    /* those three: large, in .sram */
void  UF_Set(UltimateFactory *f, int param, int value);         /* clamps to UF_RANGE */
void  UF_Load(UltimateFactory *f, const uint16_t p[P_COUNT]);   /* click-free */
void  UF_SetLevelDb(UltimateFactory *f, float dB);
void  UF_SetInputDb(UltimateFactory *f, float dB);              /* trim for ADC and pickup, -12..+12 */
void  UF_SetOut(UltimateFactory *f, int mode);
void  UF_SetBypass(UltimateFactory *f, bool on);                /* clean through, echoes ring out */
void  UF_SetFreeze(UltimateFactory *f, bool on);                /* holds the reverb (else the delay) as a pad */
void  UF_Service(UltimateFactory *f);
void  UF_Process(UltimateFactory *f, const float *in, float *left, float *right, int n);   /* n: always 64 (the cabinet needs whole blocks) */
/* Call after each block with the share of its time used.  Overloaded for ten blocks in a row:
 * drop the reverb, then the modulation, so the menu never freezes.  UF_Set tries again. */
void  UF_ReportLoad(UltimateFactory *f, float load);
int   UF_Shed(const UltimateFactory *f);                        /* 0 = nothing dropped */
float UF_InputPeak(UltimateFactory *f);                         /* 0..1 since the last call */
float UF_GateDb(int knob);
float UF_ModRateHz(int type, int knob);
float UF_ToneHz(int knob);
float UF_CutHz(int param, int knob);                            /* cab low cut / high cut; 0 = off */
float UF_EchoMaxMs(int type);
/* stock Rate/Depth/Mix knobs of a modulation unit, loaded when the user picks it */
void  UF_ModStock(int type, uint16_t knob[3]);
/* Tuner: output muted while on.  Hz = 0 without a steady note.  Within 1 cent, 60..1000 Hz. */
void  UF_SetTuner(UltimateFactory *f, bool on);
float UF_TunerHz(UltimateFactory *f);
#ifdef __cplusplus
}
#endif
#endif
