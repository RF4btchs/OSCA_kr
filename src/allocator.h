#ifndef ALLOCATOR_H
#define ALLOCATOR_H

#include <stddef.h>

/* Общий интерфейс двух аллокаторов. Память аллокатор не запрашивает:
 * ему передают готовую область, и служебные данные лежат в ней же. */
typedef struct Allocator Allocator;

struct Allocator {
    const char *name;
    void  *(*alloc)(Allocator *a, size_t size);
    void  *(*free)(Allocator *a, void *block);
    size_t (*block_size)(const Allocator *a, const void *block);
    size_t (*free_bytes)(const Allocator *a);
    void   (*dump)(const Allocator *a);
};

/* Создание аллокатора в области realMemory размера memory_size.
 * NULL - область слишком мала. */
Allocator *createPow2Allocator(void *realMemory, size_t memory_size);
Allocator *createBuddyAllocator(void *realMemory, size_t memory_size);

/* Выделить не меньше block_size байт, адрес кратен 16.
 * NULL - памяти нет или block_size == 0. */
static inline void *mem_alloc(Allocator *a, size_t block_size)
{
    return a->alloc(a, block_size);
}

/* Вернуть блок. NULL - успех; иначе вернётся сам block: это чужой адрес
 * или повторное освобождение, состояние аллокатора не изменилось. */
static inline void *mem_free(Allocator *a, void *block)
{
    return a->free(a, block);
}

#endif
