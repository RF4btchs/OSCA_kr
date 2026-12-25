/* Проверка корректности обоих аллокаторов */
#include "allocator.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

#define ARENA ((size_t)4 << 20)
#define SLOTS 2000
#define STEPS 1000000

typedef Allocator *(*Create)(void *, size_t);

static int failed;

#define CHECK(c) do { if (!(c)) { failed++; \
    printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void test_basic(Create create, unsigned char *mem)
{
    Allocator *a = create(mem, ARENA);
    CHECK(a != NULL);
    if (a == NULL)
        return;
    size_t before = a->free_bytes(a);
    CHECK(create(NULL, ARENA) == NULL);
    CHECK(create(mem + ARENA, 100) == NULL);
    CHECK(mem_alloc(a, 0) == NULL);
    CHECK(mem_alloc(a, ARENA) == NULL);
    CHECK(mem_alloc(a, (size_t)-1) == NULL);
    CHECK(mem_free(a, NULL) == NULL);
    for (size_t n = 1; n <= 100000; n = n * 5 / 4 + 1) {
        unsigned char *p = mem_alloc(a, n);
        CHECK(p != NULL);
        if (p == NULL)
            continue;
        CHECK((uintptr_t)p % 16 == 0);
        CHECK(a->block_size(a, p) >= n);
        memset(p, 0xFF, n);
        CHECK(mem_free(a, p + 16) == p + 16);     /* адрес внутри блока */
        CHECK(mem_free(a, p + 1) == p + 1);
        CHECK(mem_free(a, p) == NULL);
        CHECK(mem_free(a, p) == p);               /* повторно */
    }
    int local;
    CHECK(mem_free(a, &local) == &local);         /* чужой адрес */
    CHECK(a->free_bytes(a) == before);
}

/* Случайные операции. Каждый блок целиком заполнен своим байтом: если блоки
 * пересекутся или аллокатор испортит занятый блок, байты не совпадут. */
static void test_random(Create create, unsigned char *mem)
{
    static struct { unsigned char *p; size_t n; unsigned char v; } s[SLOTS];
    memset(s, 0, sizeof s);
    Allocator *a = create(mem, ARENA);
    CHECK(a != NULL);
    if (a == NULL)
        return;
    size_t before = a->free_bytes(a);
    uint32_t seed = 18;
    long nulls = 0, bad = 0;
    for (long i = 0; i < STEPS + SLOTS; i++) {
        size_t j = i < STEPS ? rnd(&seed) % SLOTS : (size_t)(i - STEPS);
        if (s[j].p != NULL) {
            for (size_t q = 0; q < s[j].n; q++)
                bad += s[j].p[q] != s[j].v;
            bad += mem_free(a, s[j].p) != NULL;
            s[j].p = NULL;
        } else if (i < STEPS) {
            size_t limit = (size_t)16 << rnd(&seed) % 13;
            s[j].n = 1 + rnd(&seed) % limit;
            s[j].v = (unsigned char)rnd(&seed);
            s[j].p = mem_alloc(a, s[j].n);
            if (s[j].p != NULL)
                memset(s[j].p, s[j].v, s[j].n);
            else
                nulls++;
        }
    }
    CHECK(bad == 0);
    CHECK(nulls > 0);                 /* нехватка памяти тоже проверена */
    CHECK(a->free_bytes(a) == before);  /* утечек нет */
    printf("    %d operations, %ld refused (arena full), %ld errors\n",
           STEPS, nulls, bad);
}

/* Мелкими блоками занимаем всё, освобождаем, просим 1 МБ.
 * Двойники обязаны слиться, у pow2 памяти под такой блок уже нет. */
static void test_coalesce(Create create, unsigned char *mem, int merges)
{
    Allocator *a = create(mem, ARENA);
    CHECK(a != NULL);
    if (a == NULL)
        return;
    void **head = NULL, **p;
    while ((p = (void **)mem_alloc(a, 16)) != NULL) {
        *p = (void *)head;
        head = p;
    }
    while (head != NULL) {
        p = (void **)*head;
        CHECK(mem_free(a, (void *)head) == NULL);
        head = p;
    }
    CHECK((mem_alloc(a, (size_t)1 << 20) != NULL) == merges);
}

int main(void)
{
    /* сдвиг на 8 байт: область не обязана быть выровнена */
    unsigned char *pages = os_pages_alloc(ARENA + 2 * PAGE_SIZE);
    if (pages == NULL) {
        fprintf(stderr, "error: no memory for the arena\n");
        return 1;
    }
    static const struct { const char *name; Create create; int merges; } t[] = {
        {"pow2", createPow2Allocator, 0}, {"buddy", createBuddyAllocator, 1}};
    for (int i = 0; i < 2; i++) {
        for (int shift = 0; shift <= 8; shift += 8) {
            printf("%s, arena shift %d\n", t[i].name, shift);
            test_basic(t[i].create, pages + shift);
            test_random(t[i].create, pages + shift);
            test_coalesce(t[i].create, pages + shift, t[i].merges);
        }
    }
    if (os_pages_free(pages, ARENA + 2 * PAGE_SIZE) != 0)
        failed++;
    if (failed)
        printf("FAILED: %d\n", failed);
    else
        printf("ALL TESTS PASSED\n");
    return failed != 0;
}
