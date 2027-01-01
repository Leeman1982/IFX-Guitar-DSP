/* Minimal newlib syscalls (no console): silences the "not implemented"
 * link warnings and gives snprintf a heap. */
#include <errno.h>
#include <stdint.h>
#include <sys/stat.h>

extern uint8_t end, _estack;
extern uint32_t _Min_Stack_Size;
static uint8_t *s_brk = &end;

void *_sbrk(int incr) {
    uint8_t *limit = &_estack - (uint32_t)&_Min_Stack_Size;
    if (s_brk + incr > limit) { errno = ENOMEM; return (void *)-1; }
    uint8_t *prev = s_brk;
    s_brk += incr;
    return prev;
}
int _close(int fd) { (void)fd; return -1; }
int _lseek(int fd, int off, int whence) { (void)fd; (void)off; (void)whence; return 0; }
int _read(int fd, char *p, int n) { (void)fd; (void)p; (void)n; return 0; }
int _write(int fd, const char *p, int n) { (void)fd; (void)p; return n; }
int _fstat(int fd, struct stat *st) { (void)fd; st->st_mode = S_IFCHR; return 0; }
int _isatty(int fd) { (void)fd; return 1; }
int _getpid(void) { return 1; }
int _kill(int pid, int sig) { (void)pid; (void)sig; errno = EINVAL; return -1; }
void _exit(int code) { (void)code; for (;;) { } }

/* newlib-nano copies and clears byte by byte.  Audio code clears 50 KB buffers inside
 * the DMA interrupt, so these work in words.  (The M4 allows unaligned word access.) */
#define NO_LIBCALL __attribute__((used, optimize("no-tree-loop-distribute-patterns")))
typedef uint32_t __attribute__((may_alias, aligned(1))) word_u;
typedef uint32_t __attribute__((may_alias)) word_a;
NO_LIBCALL void *memcpy(void *restrict d, const void *restrict s, size_t n) {
    unsigned char *a = d; const unsigned char *b = s;
    for (; n >= 16; n -= 16, a += 16, b += 16) {
        const uint32_t p = ((const word_u *)b)[0], q = ((const word_u *)b)[1], r = ((const word_u *)b)[2], t = ((const word_u *)b)[3];
        ((word_u *)a)[0] = p; ((word_u *)a)[1] = q; ((word_u *)a)[2] = r; ((word_u *)a)[3] = t;
    }
    for (; n >= 4; n -= 4, a += 4, b += 4) *(word_u *)a = *(const word_u *)b;
    while (n--) *a++ = *b++;
    return d;
}
NO_LIBCALL void *memset(void *d, int c, size_t n) {
    unsigned char *a = d;
    const uint32_t w = (uint32_t)(unsigned char)c * 0x01010101u;
    for (; n && ((uintptr_t)a & 3u); n--) *a++ = (unsigned char)c;
    for (; n >= 32; n -= 32, a += 32) { word_a *p = (word_a *)a; p[0] = w; p[1] = w; p[2] = w; p[3] = w; p[4] = w; p[5] = w; p[6] = w; p[7] = w; }
    for (; n >= 4; n -= 4, a += 4) *(word_a *)a = w;
    while (n--) *a++ = (unsigned char)c;
    return d;
}
