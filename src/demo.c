/* Показ работы аллокаторов на маленькой области (64 КБ) */
#include "allocator.h"
#include "util.h"

#include <stdio.h>

#define ARENA ((size_t)64 * 1024)

static void demo(Allocator *a)
{
    static const size_t sizes[] = {24, 64, 100, 1000, 4096};
    enum { N = sizeof sizes / sizeof sizes[0] };
    void *p[N];

    printf("%s: free %zu of %zu bytes\n", a->name, a->free_bytes(a), ARENA);
    a->dump(a);
    const char *base = (const char *)a;
    for (int i = 0; i < N; i++) {
        p[i] = mem_alloc(a, sizes[i]);
        if (p[i] == NULL) {
            printf("  alloc(%zu) = NULL\n", sizes[i]);
            continue;
        }
        printf("  alloc(%4zu) -> +0x%05llx, block %zu\n", sizes[i],
               (unsigned long long)((const char *)p[i] - base),
               a->block_size(a, p[i]));
    }
    a->dump(a);
    for (int i = 0; i < N; i++)
        if (mem_free(a, p[i]) != NULL)
            printf("  free #%d failed\n", i);
    printf("  all blocks freed\n");
    a->dump(a);
    printf("  double free: %s\n", mem_free(a, p[0]) ? "rejected" : "MISSED");
    void *big = mem_alloc(a, 30000);
    printf("  alloc(30000) -> %s\n\n", big ? "ok" : "NULL");
}

int main(void)
{
    void *mem = os_pages_alloc(ARENA);
    if (mem == NULL) {
        fprintf(stderr, "error: no memory for the arena\n");
        return 1;
    }
    Allocator *(*const create[])(void *, size_t) = {createPow2Allocator,
                                                    createBuddyAllocator};
    for (int i = 0; i < 2; i++) {
        Allocator *a = create[i](mem, ARENA);
        if (a == NULL) {
            fprintf(stderr, "error: arena is too small\n");
            os_pages_free(mem, ARENA);
            return 1;
        }
        demo(a);
    }
    return os_pages_free(mem, ARENA) == 0 ? 0 : 1;
}
