/* Блоки по 2 в степени n: отдельный список свободных блоков на каждый
 * размер 32, 64, 128, ... Блоки не делятся и не сливаются. */
#include "allocator.h"
#include "util.h"

#include <stdint.h>
#include <stdio.h>

#define MIN_K   5u            /* 32 байта: заголовок 16 + данные 16 */
#define MAX_K   48u
#define USED    0xA110CA7Eu
#define UNUSED  0xF4EEB10Cu

/* Заголовок в начале каждого блока, свободного и занятого */
typedef struct Header {
    struct Header *next;      /* следующий свободный */
    uint32_t k;               /* размер блока 2^k */
    uint32_t magic;           /* USED или UNUSED */
} Header;

typedef struct {
    Allocator base;
    Header *list[MAX_K];
    unsigned char *begin;     /* первая страница под блоки */
    unsigned char *fresh;     /* начало ещё не нарезанной части */
    unsigned char *end;
} Pow2;

static void push(Pow2 *p, Header *h, unsigned k)
{
    h->k = k;
    h->magic = UNUSED;
    h->next = p->list[k];
    p->list[k] = h;
}

/* Список пуст: берём новую память. Мелкие блоки нарезаем сразу на всю
 * страницу, крупный блок берём один. */
static int refill(Pow2 *p, unsigned k)
{
    size_t size = (size_t)1 << k;
    size_t chunk = size < PAGE_SIZE ? PAGE_SIZE : size;
    if ((size_t)(p->end - p->fresh) < chunk)
        return -1;
    /* с конца, чтобы блоки выдавались по возрастанию адресов */
    for (size_t off = chunk; off > 0; off -= size)
        push(p, (Header *)(p->fresh + off - size), k);
    p->fresh += chunk;
    return 0;
}

static void *pow2_alloc(Allocator *a, size_t size)
{
    Pow2 *p = (Pow2 *)a;
    if (size == 0 || size > (size_t)(p->end - p->begin))
        return NULL;
    /* заголовок 16 байт, поэтому k не бывает меньше MIN_K */
    unsigned k = log2_ceil(size + sizeof(Header));
    if (k >= MAX_K)
        return NULL;
    if (p->list[k] == NULL && refill(p, k) != 0) {
        /* новой памяти нет: отдаём целиком блок большего размера */
        while (k < MAX_K && p->list[k] == NULL)
            k++;
        if (k == MAX_K)
            return NULL;
    }
    Header *h = p->list[k];
    p->list[k] = h->next;
    h->magic = USED;
    return h + 1;
}

static void *pow2_free(Allocator *a, void *block)
{
    Pow2 *p = (Pow2 *)a;
    if (block == NULL)
        return NULL;
    uintptr_t x = (uintptr_t)block;
    if (x < (uintptr_t)p->begin + sizeof(Header) ||
        x >= (uintptr_t)p->fresh || x % 16 != 0)
        return block;
    Header *h = (Header *)block - 1;
    if (h->magic != USED || h->k < MIN_K || h->k >= MAX_K)
        return block;
    push(p, h, h->k);
    return NULL;
}

static size_t pow2_block_size(const Allocator *a, const void *block)
{
    (void)a;
    return (size_t)1 << ((const Header *)block - 1)->k;
}

static size_t pow2_free_bytes(const Allocator *a)
{
    const Pow2 *p = (const Pow2 *)a;
    size_t sum = (size_t)(p->end - p->fresh);
    for (unsigned k = MIN_K; k < MAX_K; k++)
        for (const Header *h = p->list[k]; h != NULL; h = h->next)
            sum += (size_t)1 << k;
    return sum;
}

static void pow2_dump(const Allocator *a)
{
    const Pow2 *p = (const Pow2 *)a;
    printf("  [pow2]  not carved: %zu bytes; free lists:",
           (size_t)(p->end - p->fresh));
    for (unsigned k = MIN_K; k < MAX_K; k++) {
        size_t n = 0;
        for (const Header *h = p->list[k]; h != NULL; h = h->next)
            n++;
        if (n > 0)
            printf(" %zux%zu", (size_t)1 << k, n);
    }
    printf("\n");
}

Allocator *createPow2Allocator(void *realMemory, size_t memory_size)
{
    if (realMemory == NULL || memory_size < sizeof(Pow2) + 3 * PAGE_SIZE)
        return NULL;
    uintptr_t start = align_up((uintptr_t)realMemory, 16);
    uintptr_t end = ((uintptr_t)realMemory + memory_size) &
                    ~(uintptr_t)(PAGE_SIZE - 1);
    Pow2 *p = (Pow2 *)start;
    *p = (Pow2){
        .base = {"pow2", pow2_alloc, pow2_free, pow2_block_size,
                 pow2_free_bytes, pow2_dump},
        .begin = (unsigned char *)align_up(start + sizeof(Pow2), PAGE_SIZE),
        .end = (unsigned char *)end,
    };
    p->fresh = p->begin;
    return &p->base;
}
