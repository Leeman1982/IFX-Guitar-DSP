/* Runs bsp/flash_log.c on the PC against a pretend flash sector.
 *   sh run.sh */
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include "flash_log.c"                 /* run.sh copies it next to the stub board.h */
static FLASH_stub regs; static int erases;
FLASH_stub *flash_regs(void) {
    if (regs.CR & FLASH_CR_STRT) { memset((void *)(uintptr_t)SECTOR_ADDR, 0xFF, 131072); regs.CR &= ~FLASH_CR_STRT; erases++; }
    return &regs;
}
static int fails;
static void check(int ok, const char *what) { fails += !ok; printf("%s  %s\n", ok ? "PASS" : "FAIL", what); }
int main(void) {
    uint32_t *f = mmap((void *)(uintptr_t)SECTOR_ADDR, 131072, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (f == MAP_FAILED) { perror("mmap"); return 1; }
    memset(f, 0xFF, 131072);
    enum { A = 13, C = 90 };           /* Chorus Factory and Clean Factory sizes */
    const uint32_t MA = 0x43463031u, MC = 0x434C3031u;
    uint32_t a[A], c[C], r[FLASH_LOG_MAX_WORDS];
    check(!flash_log_load(MA, r, A), "empty sector: nothing to load");
    for (int i = 0; i < A; i++) a[i] = 100u + (uint32_t)i;
    for (int i = 0; i < C; i++) c[i] = 0xFFFFFFFFu - (uint32_t)i % 2u;      /* data that looks like blank flash */
    check(flash_log_save(MA, a, A) && f[0] == MA && f[14] == sum_of(f, 14) && f[15] == 0 && f[16] == ~0u, "13-word record keeps the old 64-byte layout");
    check(flash_log_save(MC, c, C) && flash_log_load(MC, r, C) && !memcmp(r, c, sizeof c), "90-word record of nearly blank data survives");
    check(flash_log_load(MA, r, A) && !memcmp(r, a, sizeof a), "the other pedal's record is still found");
    uint32_t *last = f + 16 + 5; *last ^= 4u; check(!flash_log_load(MC, r, C), "damaged record is rejected"); *last ^= 4u;
    int saves = 0; while (c[0] = (uint32_t)saves, flash_log_save(MC, c, C)) saves++;
    check(saves == (2048 - 7) / 6 && erases == 0, "fills up without ever erasing, then refuses");
    check(flash_log_load(MC, r, C) && r[0] == (uint32_t)saves - 1u, "full sector: newest record wins");
    flash_log_tidy(MC, C); check(erases == 1 && flash_log_load(MC, r, C) && r[0] == (uint32_t)saves - 1u, "tidy erases once and keeps the newest record");
    flash_log_tidy(MC, C); check(erases == 1 && flash_log_save(MC, c, C), "tidy does nothing while there is room");
    printf("%d saves per erase, %d failure(s)\n", saves, fails); return fails;
}
