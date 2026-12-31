#ifndef CF_SETTINGS_H
#define CF_SETTINGS_H
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#define SET_UNITS 12
typedef struct {                       /* knobs are stored as 0..200                */
    uint8_t unit, mono, hiss, level;   /* level: dB + 40                            */
    struct { uint8_t mode, knob[3]; } u[SET_UNITS];
} cf_settings;                         /* 52 bytes: one 64-byte flash record        */

bool settings_load(cf_settings *s);    /* false: nothing stored yet                 */
/* Call once at boot, before audio starts: erases the sector when nearly full
 * (takes 1-2 s and stops the CPU), keeping the last record. */
void settings_tidy(void);
bool settings_save(const cf_settings *s);
#ifdef __cplusplus
}
#endif
#endif
