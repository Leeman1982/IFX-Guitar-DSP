#ifndef FLASH_LOG_H
#define FLASH_LOG_H
/* Settings in the last flash sector (sector 11, 128 KB at 0x080E0000), as a log of
 * records.  A save only programs blank words, so it never erases while audio runs.
 * Every pedal uses this sector; `magic` tells their records apart.  Change it when
 * the layout of the saved data changes. */
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#define FLASH_LOG_MAX_WORDS 126u       /* of data, per record */
bool flash_log_load(uint32_t magic, void *data, uint32_t words);       /* false: nothing stored */
bool flash_log_save(uint32_t magic, const void *data, uint32_t words);
/* Once at boot, before audio starts: when the sector is nearly full, erases it (1-2 s,
 * the CPU stops) and keeps this pedal's last record. */
void flash_log_tidy(uint32_t magic, uint32_t words);
#ifdef __cplusplus
}
#endif
#endif
