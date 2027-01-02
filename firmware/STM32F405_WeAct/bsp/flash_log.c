/* See flash_log.h.  A record is: magic, data, checksum, zeros up to a multiple of 64 bytes. */
#include "flash_log.h"
#include "board.h"
#include <string.h>

#define SECTOR_ADDR  0x080E0000u
#define SLOTS        2048u             /* of 64 bytes */
#define WORDS        16u
#define RECORD(w)    (((w) + 2u + WORDS - 1u) / WORDS)       /* slots per record */

static const volatile uint32_t *slot(uint32_t i) { return (const volatile uint32_t *)(uintptr_t)SECTOR_ADDR + i * WORDS; }
static uint32_t sum_of(const uint32_t *r, uint32_t words) {
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < words; i++) h = (h ^ r[i]) * 16777619u;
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

bool flash_log_load(uint32_t magic, void *data, uint32_t words) {
    uint32_t r[FLASH_LOG_MAX_WORDS + 2u];
    if (words > FLASH_LOG_MAX_WORDS) return false;
    for (uint32_t i = first_blank(); i-- > 0;) {
        if (slot(i)[0] != magic || i + RECORD(words) > SLOTS) continue;
        for (uint32_t k = 0; k < words + 2u; k++) r[k] = slot(i)[k];
        if (r[words + 1u] == sum_of(r, words + 1u)) { memcpy(data, &r[1], words * 4u); return true; }
    }
    return false;
}

bool flash_log_save(uint32_t magic, const void *data, uint32_t words) {
    uint32_t r[FLASH_LOG_MAX_WORDS + 2u];
    const uint32_t i = first_blank(), all = RECORD(words) * WORDS;
    if (words > FLASH_LOG_MAX_WORDS || i + RECORD(words) > SLOTS) return false;
    r[0] = magic; memcpy(&r[1], data, words * 4u); r[words + 1u] = sum_of(r, words + 1u);
    unlock();
    FLASH->CR = FLASH_CR_PSIZE_1 | FLASH_CR_PG;            /* 32-bit programming */
    bool ok = true;
    for (uint32_t k = 0; k < all; k++) {
        const uint32_t v = k < words + 2u ? r[k] : 0u;
        ((volatile uint32_t *)slot(i))[k] = v;
        while (FLASH->SR & FLASH_SR_BSY) { }               /* ~16 us: flash reads stall */
        board_delay_us(400);                               /* leave room for the audio IRQ */
    }
    lock_and_flush();
    for (uint32_t k = 0; k < all; k++) ok = ok && slot(i)[k] == (k < words + 2u ? r[k] : 0u);
    return ok;
}

void flash_log_erase(void) {
    unlock();
    FLASH->CR = FLASH_CR_PSIZE_1 | FLASH_CR_SER | (11u << FLASH_CR_SNB_Pos);
    FLASH->CR |= FLASH_CR_STRT;
    __DSB();
    while (FLASH->SR & FLASH_SR_BSY) { }
    lock_and_flush();
}
bool flash_log_full(uint32_t slots) { return first_blank() + slots >= SLOTS; }

void flash_log_tidy(uint32_t magic, uint32_t words) {
    uint32_t keep[FLASH_LOG_MAX_WORDS];
    if (!flash_log_full(64u * RECORD(words))) return;      /* room for 64 more saves */
    const bool have = flash_log_load(magic, keep, words);
    flash_log_erase();
    if (have) flash_log_save(magic, keep, words);
}
