#ifndef CL_SETTINGS_H
#define CL_SETTINGS_H
#include <stdint.h>
#include "clean_factory.h"
#include "flash_log.h"
#define SET_MAGIC 0x434C3031u          /* "CL01": change it when this struct, the order of the  */
typedef struct {                       /* parameters or the meaning of a type number changes     */
    uint16_t preset, mono, level, spare;                 /* level: dB + 40 */
    uint16_t p[CL_PRESETS][P_COUNT];
} cl_settings;
#define SET_WORDS (sizeof(cl_settings) / 4u)
#endif
