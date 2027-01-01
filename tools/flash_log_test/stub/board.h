/* Just enough of the chip for flash_log.c on a PC. */
#pragma once
#include <stdint.h>
typedef struct { volatile uint32_t CR, KEYR, SR, ACR; } FLASH_stub;
FLASH_stub *flash_regs(void);
#define FLASH flash_regs()
enum { FLASH_CR_LOCK = 1, FLASH_CR_PSIZE_1 = 2, FLASH_CR_PG = 4, FLASH_CR_SER = 8, FLASH_CR_STRT = 16, FLASH_CR_SNB_Pos = 8,
       FLASH_SR_BSY = 1, FLASH_SR_EOP = 2, FLASH_SR_SOP = 4, FLASH_SR_WRPERR = 8, FLASH_SR_PGAERR = 16, FLASH_SR_PGPERR = 32, FLASH_SR_PGSERR = 64,
       FLASH_ACR_DCEN = 1, FLASH_ACR_DCRST = 2 };
static inline void board_delay_us(uint32_t us) { (void)us; }
static inline void __DSB(void) { }
