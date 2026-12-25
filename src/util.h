#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>
#include <stdint.h>

#define PAGE_SIZE ((size_t)4096)

/* Страницы у ядра: VirtualAlloc в Windows, mmap в Linux.
 * NULL - ошибка, причина печатается в stderr */
void *os_pages_alloc(size_t size);
int   os_pages_free(void *p, size_t size);

/* Монотонное время в наносекундах */
uint64_t os_time_ns(void);

/* Один процессор и высокий приоритет. 0 - успех */
int os_pin_thread(void);

/* Наименьшее k, при котором 2^k >= n (n >= 1) */
static inline unsigned log2_ceil(size_t n)
{
    return n <= 1 ? 0u : 64u - (unsigned)__builtin_clzll(n - 1);
}

static inline uintptr_t align_up(uintptr_t x, size_t a)
{
    return (x + a - 1) & ~(uintptr_t)(a - 1);
}

/* xorshift32: одинаковая последовательность при одинаковом seed */
static inline uint32_t rnd(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}

#endif
