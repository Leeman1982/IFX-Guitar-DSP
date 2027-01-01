#include "settings.h"
#include "flash_log.h"
#define MAGIC 0x43463031u              /* "CF01": change it when cf_settings changes */
#define WORDS (sizeof(cf_settings) / 4u)
_Static_assert(sizeof(cf_settings) % 4u == 0 && WORDS <= FLASH_LOG_MAX_WORDS, "cf_settings size");

bool settings_load(cf_settings *s)       { return flash_log_load(MAGIC, s, WORDS); }
bool settings_save(const cf_settings *s) { return flash_log_save(MAGIC, s, WORDS); }
void settings_tidy(void)                 { flash_log_tidy(MAGIC, WORDS); }
