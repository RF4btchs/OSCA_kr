/* Алгоритм двойников: большой блок делится пополам до нужного размера,
 * при освобождении блок сливается со своим свободным двойником. */
#include "allocator.h"
#include "util.h"

#include <stdint.h>
#include <stdio.h>

#define MIN_K   5u            /* 32 байта: в свободном блоке два указателя */
#define MAX_K   48u
#define FREE_BLOCK 0x40u
#define USED_BLOCK 0x80u
#define K_MASK     0x3Fu

typedef struct Node {
    struct Node *next;
    struct Node *prev;
} Node;

typedef struct {
    Allocator base;
    Node *list[MAX_K];
    unsigned char *data;      /* начало области блоков */
    size_t size;              /* её размер, кратен странице */
    /* Байт на каждые 32 байта области. В начале блока - состояние и k,
     * внутри блока 0. Заголовков в самих блоках нет. */
    unsigned char *map;
} Buddy;

static void push(Buddy *b, size_t off, unsigned k)
{
    Node *n = (Node *)(b->data + off);
    n->prev = NULL;
    n->next = b->list[k];
    if (n->next != NULL)
        n->next->prev = n;
    b->list[k] = n;
    b->map[off >> MIN_K] = (unsigned char)(FREE_BLOCK | k);
}

static void unlink_node(Buddy *b, Node *n, unsigned k)
{
    if (n->prev != NULL)
        n->prev->next = n->next;
    else
        b->list[k] = n->next;
    if (n->next != NULL)
        n->next->prev = n->prev;
}

static void *buddy_alloc(Allocator *a, size_t size)
{
    Buddy *b = (Buddy *)a;
    if (size == 0 || size > b->size)
        return NULL;
    unsigned want = log2_ceil(size);
    if (want < MIN_K)
        want = MIN_K;
    unsigned k = want;
    while (k < MAX_K && b->list[k] == NULL)
        k++;
    if (k >= MAX_K)
        return NULL;
    Node *n = b->list[k];
    unlink_node(b, n, k);
    size_t off = (size_t)((unsigned char *)n - b->data);
    /* делим пополам: левую половину оставляем себе, правую - в список */
    while (k > want) {
        k--;
        push(b, off + ((size_t)1 << k), k);
    }
    b->map[off >> MIN_K] = (unsigned char)(USED_BLOCK | k);
    return n;
}

static void *buddy_free(Allocator *a, void *block)
{
    Buddy *b = (Buddy *)a;
    if (block == NULL)
        return NULL;
    uintptr_t x = (uintptr_t)block, base = (uintptr_t)b->data;
    if (x < base || x >= base + b->size || (x - base) % (1u << MIN_K) != 0)
        return block;
    size_t off = x - base;
    if ((b->map[off >> MIN_K] & USED_BLOCK) == 0)
        return block;
    unsigned k = b->map[off >> MIN_K] & K_MASK;
    b->map[off >> MIN_K] = 0;
    for (;;) {
        size_t size = (size_t)1 << k;
        size_t twin = off ^ size;        /* адрес двойника */
        if (twin + size > b->size ||
            b->map[twin >> MIN_K] != (FREE_BLOCK | k))
            break;                       /* двойник занят или разделён */
        unlink_node(b, (Node *)(b->data + twin), k);
        b->map[twin >> MIN_K] = 0;
        off &= ~size;
        k++;
    }
    push(b, off, k);
    return NULL;
}

static size_t buddy_block_size(const Allocator *a, const void *block)
{
    const Buddy *b = (const Buddy *)a;
    size_t off = (size_t)((const unsigned char *)block - b->data);
    return (size_t)1 << (b->map[off >> MIN_K] & K_MASK);
}

static size_t buddy_free_bytes(const Allocator *a)
{
    const Buddy *b = (const Buddy *)a;
    size_t sum = 0;
    for (unsigned k = MIN_K; k < MAX_K; k++)
        for (const Node *n = b->list[k]; n != NULL; n = n->next)
            sum += (size_t)1 << k;
    return sum;
}

static void buddy_dump(const Allocator *a)
{
    const Buddy *b = (const Buddy *)a;
    printf("  [buddy] free lists:");
    for (unsigned k = MIN_K; k < MAX_K; k++) {
        size_t n = 0;
        for (const Node *p = b->list[k]; p != NULL; p = p->next)
            n++;
        if (n > 0)
            printf(" %zux%zu", (size_t)1 << k, n);
    }
    printf("\n");
}

Allocator *createBuddyAllocator(void *realMemory, size_t memory_size)
{
    size_t map_size = (memory_size >> MIN_K) + 1;
    if (realMemory == NULL ||
        memory_size < sizeof(Buddy) + map_size + 3 * PAGE_SIZE)
        return NULL;
    uintptr_t start = align_up((uintptr_t)realMemory, 16);
    uintptr_t end = ((uintptr_t)realMemory + memory_size) &
                    ~(uintptr_t)(PAGE_SIZE - 1);
    uintptr_t data = align_up(start + sizeof(Buddy) + map_size, PAGE_SIZE);
    Buddy *b = (Buddy *)start;
    *b = (Buddy){
        .base = {"buddy", buddy_alloc, buddy_free, buddy_block_size,
                 buddy_free_bytes, buddy_dump},
        .data = (unsigned char *)data,
        .size = end - data,
        .map = (unsigned char *)(b + 1),
    };
    for (size_t i = 0; i < map_size; i++)
        b->map[i] = 0;
    /* размер области - не степень двойки: раскладываем его на блоки
     * по убыванию, например 62 МБ = 32 + 16 + 8 + 4 + 2 */
    size_t off = 0;
    for (unsigned k = MAX_K; k-- > MIN_K;) {
        if ((b->size >> k) & 1) {
            push(b, off, k);
            off += (size_t)1 << k;
        }
    }
    return &b->base;
}
