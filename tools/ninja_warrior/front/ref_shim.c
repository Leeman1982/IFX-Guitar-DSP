/* The component-level pedal models of ../../../firmware/ZombiSS_MultiEffect as the reference for the drives. */
#include "ifx_boost_factory.h"
#include <string.h>
static IFX_BoostFactory b;      /* stock voices; the Rangemaster behind a buffer, as it sits here */
void r_set(int model, float drive, float tone) {
    IFX_BF_Init(&b, 48000.0f); IFX_BF_SetModel(&b, (uint8_t)model); IFX_BF_SetVoice(&b, model == 8 ? 2 : 0); IFX_BF_SetDrive(&b, drive); IFX_BF_SetTone(&b, tone); IFX_BF_SetLevelDb(&b, 0.0f); IFX_BF_Service(&b);
    float x[64]; for (int i = 0; i < 1500; i++) { memset(x, 0, sizeof x); IFX_BF_Process(&b, x, 64); }
}
void r_run(const float *in, float *out, int n) { for (int i = 0; i + 64 <= n; i += 64) { memcpy(out + i, in + i, 256); IFX_BF_Process(&b, out + i, 64); } }
