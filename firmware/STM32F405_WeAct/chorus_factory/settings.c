/* Settings in the last flash sector (sector 11, 128 KB at 0x080E0000), as a log
 * of 64-byte records.  A save only programs blank words, so it never erases
 * while audio is running; the sector is erased at boot, every ~2000 saves. */
#include "settings.h"
#include "board.h"
#include <string.h>

#define SECTOR_ADDR  0x080E0000u
#define SLOTS        2048u
#define WORDS        16u
#define MAGIC        0x43463031u       /* "CF01": change it when cf_settings changes */

typedef union {
    struct { uint32_t magic; cf_settings s; uint32_t sum; } r;
    uint32_t w[WORDS];
} record;
_Static_assert(sizeof(record) == WORDS * 4u, "settings record must be 64 bytes");

static const volatile uint32_t *slot(uint32_t i) { return (const volatile uint32_t *)SECTOR_ADDR + i * WORDS; }
static uint32_t sum_of(const record *r) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < offsetof(record, r.sum) / 4u; i++) h = (h ^ r->w[i]) * 16777619u;
    return h;
}
static bool blank(uint32_t i) {
    for (uint32_t k = 0; k < WORDS; k++) if (slot(i)[k] != 0xFFFFFFFFu) return false;
    return true;
}
static uint32_t first_blank(void) {        /* records are written in order */
    uint32_t i = SLOTS;
    while (i > 0 && blank(i - 1)) i--;
    return i;
}
static void unlock(void) {
    if (FLASH->CR & FLASH_CR_LOCK) { FLASH->KEYR = 0x45670123u; FLASH->KEYR = 0xCDEF89ABu; }
    while (FLASH->SR & FLASH_SR_BSY) { }
    FLASH->SR = FLASH_SR_EOP | FLASH_SR_SOP | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR;
}
static void lock_and_flush(void) {
    FLASH->CR = FLASH_CR_LOCK;
    FLASH->ACR &= ~FLASH_ACR_DCEN;         /* drop stale "blank" lines from the data cache */
    FLASH->ACR |= FLASH_ACR_DCRST;
    FLASH->ACR &= ~FLASH_ACR_DCRST;
    FLASH->ACR |= FLASH_ACR_DCEN;
}

bool settings_load(cf_settings *s) {
    for (uint32_t i = first_blank(); i-- > 0;) {
        record r;
        for (uint32_t k = 0; k < WORDS; k++) r.w[k] = slot(i)[k];
        if (r.r.magic == MAGIC && r.r.sum == sum_of(&r)) { *s = r.r.s; return true; }
    }
    return false;
}

bool settings_save(const cf_settings *s) {
    const uint32_t i = first_blank();
    if (i >= SLOTS) return false;
    record r;
    memset(&r, 0, sizeof r);
    r.r.magic = MAGIC; r.r.s = *s; r.r.sum = sum_of(&r);
    unlock();
    FLASH->CR = FLASH_CR_PSIZE_1 | FLASH_CR_PG;            /* 32-bit programming */
    for (uint32_t k = 0; k < WORDS; k++) {
        ((volatile uint32_t *)slot(i))[k] = r.w[k];
        while (FLASH->SR & FLASH_SR_BSY) { }               /* ~16 us: flash reads stall */
        board_delay_us(200);                               /* leave room for the audio IRQ */
    }
    lock_and_flush();
    for (uint32_t k = 0; k < WORDS; k++) if (slot(i)[k] != r.w[k]) return false;
    return true;
}

void settings_tidy(void) {
    if (first_blank() < SLOTS - 64u) return;
    cf_settings s;
    const bool have = settings_load(&s);
    unlock();
    FLASH->CR = FLASH_CR_PSIZE_1 | FLASH_CR_SER | (11u << FLASH_CR_SNB_Pos);
    FLASH->CR |= FLASH_CR_STRT;
    __DSB();
    while (FLASH->SR & FLASH_SR_BSY) { }
    lock_and_flush();
    if (have) settings_save(&s);
}
