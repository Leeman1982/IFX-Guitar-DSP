#ifndef UF_SETTINGS_H
#define UF_SETTINGS_H
#include <stdint.h>
#include "ultimate.h"
#include "flash_log.h"
/* "NW1" and a record number in the low byte: 0 = globals, 1.. = presets.  Change the "1" when these
 * structs, the order of the parameters or the meaning of a type number change. */
#define SET_MAGIC 0x4E573100u
typedef struct { uint16_t preset, out, level, input, hold, spare; } uf_globals;    /* level: dB + 40, input: dB + 12 */
typedef struct { uint16_t p[P_COUNT + (P_COUNT & 1)]; } uf_slot;
typedef struct { uf_globals g; uf_slot p[UF_PRESETS]; } uf_settings;
#define RECORDS (1u + 2u * UF_PRESETS)  /* flash log slots for a full set */
#endif
