/* Сравнение аллокаторов: фактор использования и скорость.
 * Запуск: bench.exe [папка]. Таблицы печатаются на экран и пишутся
 * в <папка>\*.csv, по умолчанию results. */
#include "allocator.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <x86intrin.h>

#define ARENA   ((size_t)64 << 20)
#define MAX_OPS 20000          /* блоков в одной серии */
#define REPS    101            /* повторов серии, берётся медиана */
#define SLOTS   8192
#define TRACE   200000         /* операций в смешанной нагрузке */
#define TRACE_REPS 31
#define PATH_LEN 260

typedef Allocator *(*Create)(void *, size_t);

static const Create create[2] = {createPow2Allocator, createBuddyAllocator};
static const char *const names[2] = {"pow2", "buddy"};
static void *arena;
static double ns_per_tick;
static const char *out_dir = "results";

/* ---------- время ---------- */

/* lfence не даёт процессору переставить измеряемый код через rdtsc */
static inline uint64_t ticks(void)
{
    _mm_lfence();
    uint64_t t = __rdtsc();
    _mm_lfence();
    return t;
}

static void calibrate(void)
{
    uint64_t a = os_time_ns(), b;
    uint64_t t = ticks();
    do
        b = os_time_ns();
    while (b - a < 500000000u);
    t = ticks() - t;
    ns_per_tick = (double)(b - a) / (double)t;
}

/* Пустой аллокатор: тот же вызов по указателю, но без работы.
 * Его время - накладные расходы измерения, оно вычитается. */
static void *null_alloc(Allocator *a, size_t size)
{
    (void)size;
    return a;
}

static void *null_free(Allocator *a, void *block)
{
    (void)a;
    (void)block;
    return NULL;
}

static Allocator null_allocator = {.name = "null", .alloc = null_alloc,
                                   .free = null_free};

static int cmp_u64(const void *x, const void *y)
{
    uint64_t a = *(const uint64_t *)x, b = *(const uint64_t *)y;
    return (a > b) - (a < b);
}

static uint64_t median(uint64_t *v, size_t n)
{
    qsort(v, n, sizeof *v, cmp_u64);
    return v[n / 2];
}

/* _Noreturn: после die выполнение не продолжается, это важно
 * и компилятору, и статическим анализаторам */
static _Noreturn void die(const char *msg)
{
    fprintf(stderr, "error: %s\n", msg);
    exit(1);
}

static FILE *csv_open(const char *name, const char *header)
{
    char path[PATH_LEN];
    int len = snprintf(path, sizeof path, "%s/%s", out_dir, name);
    FILE *f = len > 0 && len < PATH_LEN ? fopen(path, "w") : NULL;
    if (f == NULL)
        die("cannot create a csv file (does the output folder exist?)");
    fprintf(f, "%s\n", header);
    return f;
}

static Allocator *make(int i)
{
    Allocator *a = create[i](arena, ARENA);
    if (a == NULL)
        die("arena is too small");
    return a;
}

/* ---------- размеры запросов ---------- */

typedef enum { D_POW2, D_POW2P1, D_SMALL, D_UNIFORM, D_LOG, D_COUNT } Dist;
static const char *const dist_names[D_COUNT] = {
    "2^n", "2^n+1", "uniform 1..256", "uniform 1..4096", "log 16..4096"};

static size_t next_size(Dist d, uint32_t *s)
{
    switch (d) {
    case D_POW2:    return (size_t)32 << rnd(s) % 8;        /* 32..4096 */
    case D_POW2P1:  return ((size_t)32 << rnd(s) % 7) + 1;  /* 33..2049 */
    case D_SMALL:   return 1 + rnd(s) % 256;
    case D_UNIFORM: return 1 + rnd(s) % 4096;
    default: {      /* степень равновероятна, внутри неё равномерно */
        size_t b = (size_t)16 << rnd(s) % 8;
        return b + rnd(s) % b;
    }
    }
}

/* ---------- фактор использования ---------- */

typedef struct { void *p; size_t n; } Slot;

static void bench_util(Slot *s, size_t max)
{
    FILE *f = csv_open("util.csv",
                       "dist,allocator,fill,block_fill,steady");
    printf("1. Utilization, %% (requested bytes / arena)\n");
    printf("%-16s %-6s %9s %12s %9s\n", "sizes", "alloc", "fill",
           "in blocks", "steady");
    for (int d = 0; d < D_COUNT; d++) {
        for (int i = 0; i < 2; i++) {
            Allocator *a = make(i);
            uint32_t seed = 18;
            size_t n = 0, live = 0, granted = 0;
            /* заполняем до первого отказа */
            for (; n < max; n++) {
                s[n].n = next_size((Dist)d, &seed);
                s[n].p = mem_alloc(a, s[n].n);
                if (s[n].p == NULL)
                    break;
                live += s[n].n;
                granted += a->block_size(a, s[n].p);
            }
            if (n == max || n == 0)
                die("slot array is too small");
            double fill = (double)live / (double)ARENA;
            double blocks = (double)live / (double)granted;
            /* область заполнена: заменяем случайные блоки новыми.
             * При отказе освобождаем ещё один и пробуем снова. */
            double sum = 0;
            long cnt = 0;
            long steps = 3000000;
            for (long t = 0; t < steps; t++) {
                size_t want = next_size((Dist)d, &seed);
                void *p;
                while ((p = mem_alloc(a, want)) == NULL) {
                    if (n == 0)
                        die("empty arena refused a block");
                    size_t j = rnd(&seed) % n;
                    live -= s[j].n;
                    if (mem_free(a, s[j].p) != NULL)
                        die("free failed");
                    s[j] = s[--n];
                }
                if (n == max)
                    die("slot array is too small");
                s[n++] = (Slot){p, want};
                live += want;
                if (t >= steps / 2) {
                    sum += (double)live;
                    cnt++;
                }
            }
            double steady = sum / (double)cnt / (double)ARENA;
            printf("%-16s %-6s %8.1f%% %11.1f%% %8.1f%%\n", dist_names[d],
                   names[i], fill * 100, blocks * 100, steady * 100);
            fprintf(f, "%s,%s,%.4f,%.4f,%.4f\n", dist_names[d], names[i],
                    fill, blocks, steady);
        }
    }
    fclose(f);
}

/* Программа сменила фазу: были блоки по 100 байт, нужны по 4000.
 * keep: 0 - освободили все, m - каждый m-й по порядку выделения остался. */
static void bench_phase(Slot *s, size_t max)
{
    static const int keep[] = {0, 256, 64, 2};
    FILE *f = csv_open("phase.csv", "keep,allocator,free,reused");
    printf("\n2. Phase change: 100-byte blocks freed, then 4000-byte ones\n");
    printf("%-16s %-6s %14s %18s\n", "kept blocks", "alloc", "free, MB",
           "got as 4000 B, MB");
    for (size_t q = 0; q < sizeof keep / sizeof keep[0]; q++) {
        for (int i = 0; i < 2; i++) {
            Allocator *a = make(i);
            size_t n = 0;
            while (n < max && (s[n].p = mem_alloc(a, 100)) != NULL)
                n++;
            for (size_t j = 0; j < n; j++)
                if (keep[q] == 0 || j % (size_t)keep[q] != 0)
                    if (mem_free(a, s[j].p) != NULL)
                        die("free failed");
            double mb = 1024.0 * 1024.0;
            double free_mb = (double)a->free_bytes(a) / mb;
            size_t got = 0;
            while (mem_alloc(a, 4000) != NULL)
                got += 4000;
            char name[32];
            if (keep[q] == 0)
                snprintf(name, sizeof name, "none");
            else
                snprintf(name, sizeof name, "1 of %d", keep[q]);
            printf("%-16s %-6s %14.1f %18.1f\n", name, names[i], free_mb,
                   (double)got / mb);
            fprintf(f, "%s,%s,%.2f,%.2f\n", name, names[i], free_mb,
                    (double)got / mb);
        }
    }
    fclose(f);
}

/* ---------- скорость сериями ---------- */

static void shuffle(uint32_t *v, size_t n)
{
    uint32_t seed = 7;
    for (size_t i = 0; i < n; i++)
        v[i] = (uint32_t)i;
    for (size_t i = n; i > 1; i--) {
        size_t j = rnd(&seed) % i;
        uint32_t t = v[i - 1];
        v[i - 1] = v[j];
        v[j] = t;
    }
}

static uint64_t time_alloc(Allocator *a, void **p, size_t n, size_t size)
{
    uint64_t t = ticks();
    for (size_t i = 0; i < n; i++)
        p[i] = mem_alloc(a, size);
    return ticks() - t;
}

static uint64_t time_free(Allocator *a, void **p, const uint32_t *order,
                          size_t n)
{
    uint64_t t = ticks();
    for (size_t i = 0; i < n; i++)
        mem_free(a, p[order[i]]);
    return ticks() - t;
}

/* Один блок выделяется и сразу освобождается в пустой области */
static uint64_t time_pair(Allocator *a, size_t n, size_t size)
{
    uint64_t t = ticks();
    for (size_t i = 0; i < n; i++)
        mem_free(a, mem_alloc(a, size));
    return ticks() - t;
}

static void bench_speed(void)
{
    /* WARM - после освобождения вразнобой, SEQ - после освобождения
     * в обратном порядке: список свободных снова идёт по адресам */
    enum { FRESH, WARM, SEQ, FREE, PAIR, KINDS };
    static const size_t sizes[] = {16, 48, 100, 200, 500, 1000, 2000,
                                   4000, 8000, 16000, 64000};
    static void *p[MAX_OPS];
    static uint32_t order[MAX_OPS], back[MAX_OPS];
    static uint64_t v[3][KINDS][REPS];
    FILE *f = csv_open("speed.csv",
                       "size,allocator,alloc_fresh,alloc_warm,alloc_seq,free,pair");
    printf("\n3. Speed, ns per operation (median of %d runs)\n", REPS);
    printf("%7s %6s %-6s %12s %12s %12s %8s %12s\n", "size", "blocks", "alloc",
           "alloc fresh", "alloc warm", "alloc seq", "free", "alloc+free");
    for (size_t q = 0; q < sizeof sizes / sizeof sizes[0]; q++) {
        size_t size = sizes[q];
        size_t n = ARENA / 2 / ((size_t)1 << log2_ceil(size + 16));
        if (n > MAX_OPS)
            n = MAX_OPS;
        shuffle(order, n);
        for (size_t j = 0; j < n; j++)
            back[j] = (uint32_t)(n - 1 - j);
        /* аллокаторы чередуются, чтобы изменение частоты процессора
         * задело всех одинаково */
        for (int r = 0; r < REPS; r++) {
            for (int i = 0; i < 3; i++) {
                Allocator *a = i < 2 ? make(i) : &null_allocator;
                v[i][PAIR][r] = time_pair(a, n, size);
                if (i < 2)
                    a = make(i);
                v[i][FRESH][r] = time_alloc(a, p, n, size);
                for (size_t j = 0; j < n; j++)
                    if (p[j] == NULL)
                        die("speed test ran out of memory");
                time_free(a, p, order, n);
                v[i][WARM][r] = time_alloc(a, p, n, size);
                v[i][FREE][r] = time_free(a, p, order, n);
                time_alloc(a, p, n, size);
                time_free(a, p, back, n);
                v[i][SEQ][r] = time_alloc(a, p, n, size);
            }
        }
        double base[KINDS];
        for (int k = 0; k < KINDS; k++)
            base[k] = (double)median(v[2][k], REPS);
        for (int i = 0; i < 2; i++) {
            double ns[KINDS];
            for (int k = 0; k < KINDS; k++)
                ns[k] = ((double)median(v[i][k], REPS) - base[k]) *
                        ns_per_tick / (double)n;
            printf("%7zu %6zu %-6s %12.1f %12.1f %12.1f %8.1f %12.1f\n", size, n,
                   names[i], ns[FRESH], ns[WARM], ns[SEQ], ns[FREE],
                   ns[PAIR]);
            fprintf(f, "%zu,%s,%.2f,%.2f,%.2f,%.2f,%.2f\n", size, names[i],
                    ns[FRESH], ns[WARM], ns[SEQ], ns[FREE], ns[PAIR]);
        }
    }
    fclose(f);
}

/* ---------- смешанная нагрузка ---------- */

typedef struct { uint32_t slot, size; } Op;     /* size == 0 - free */

static void print_quantiles(FILE *f, const char *name, const char *op,
                            uint64_t *v, size_t n, uint64_t base)
{
    static const double q[] = {0.5, 0.9, 0.99, 0.999, 1.0};
    qsort(v, n, sizeof *v, cmp_u64);
    printf("%-6s %-6s", name, op);
    fprintf(f, "%s,%s", name, op);
    for (size_t i = 0; i < sizeof q / sizeof q[0]; i++) {
        uint64_t t = v[(size_t)((double)(n - 1) * q[i])];
        double ns = (double)(t > base ? t - base : 0) * ns_per_tick;
        printf(" %8.0f", ns);
        fprintf(f, ",%.1f", ns);
    }
    printf("\n");
    fprintf(f, "\n");
}

static void bench_mixed(void)
{
    static Op op[TRACE];
    static uint64_t best[3][TRACE];
    static uint64_t tmp[TRACE];
    static void *p[SLOTS];
    static unsigned char busy[SLOTS];
    static uint64_t total[3][TRACE_REPS];
    uint32_t seed = 18;

    /* последовательность операций готовится заранее, вне замера */
    for (size_t i = 0; i < TRACE; i++) {
        uint32_t j = rnd(&seed) % SLOTS;
        op[i].slot = j;
        op[i].size = busy[j] ? 0 : (uint32_t)next_size(D_LOG, &seed);
        busy[j] = !busy[j];
    }
    for (int r = 0; r < TRACE_REPS; r++) {
        for (int i = 0; i < 3; i++) {
            Allocator *a = i < 2 ? make(i) : &null_allocator;
            /* проход 1: общее время */
            uint64_t t = ticks();
            for (size_t k = 0; k < TRACE; k++) {
                if (op[k].size)
                    p[op[k].slot] = mem_alloc(a, op[k].size);
                else
                    mem_free(a, p[op[k].slot]);
            }
            total[i][r] = ticks() - t;
            /* проход 2: каждая операция отдельно. Минимум по повторам
             * убирает прерывания и оставляет работу алгоритма. */
            if (i < 2)
                a = make(i);
            for (size_t k = 0; k < TRACE; k++) {
                t = ticks();
                if (op[k].size)
                    p[op[k].slot] = mem_alloc(a, op[k].size);
                else
                    mem_free(a, p[op[k].slot]);
                t = ticks() - t;
                if (r == 0 || t < best[i][k])
                    best[i][k] = t;
            }
        }
    }
    double base = (double)median(total[2], TRACE_REPS);
    printf("\n4. Mixed load: %d operations, sizes %s\n", TRACE,
           dist_names[D_LOG]);
    FILE *f = csv_open("mixed.csv", "allocator,ns_per_op");
    for (int i = 0; i < 2; i++) {
        double ns = ((double)median(total[i], TRACE_REPS) - base) *
                    ns_per_tick / TRACE;
        printf("%-6s %.1f ns per operation\n", names[i], ns);
        fprintf(f, "%s,%.2f\n", names[i], ns);
    }
    fclose(f);

    printf("\nLatency of single operations, ns\n");
    printf("%-6s %-6s %8s %8s %8s %8s %8s\n", "alloc", "op", "p50", "p90",
           "p99", "p99.9", "max");
    f = csv_open("latency.csv", "allocator,op,p50,p90,p99,p999,max");
    uint64_t empty = median(best[2], TRACE);
    for (int i = 0; i < 2; i++) {
        for (int is_free = 0; is_free < 2; is_free++) {
            size_t n = 0;
            for (size_t k = 0; k < TRACE; k++)
                if ((op[k].size == 0) == is_free)
                    tmp[n++] = best[i][k];
            print_quantiles(f, names[i], is_free ? "free" : "alloc", tmp, n,
                            empty);
        }
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    if (argc > 1)
        out_dir = argv[1];
    /* один процессор и высокий приоритет: меньше помех от планировщика */
    if (os_pin_thread() != 0)
        fprintf(stderr, "warning: affinity or priority not set\n");
    arena = os_pages_alloc(ARENA);
    size_t max = ARENA / 32;
    Slot *slots = os_pages_alloc(max * sizeof *slots);
    if (arena == NULL || slots == NULL)
        die("no memory for the arena");
    /* обращаемся ко всем страницам заранее, чтобы page fault не попал
     * в замер */
    memset(arena, 1, ARENA);
    memset(slots, 0, max * sizeof *slots);
    calibrate();
    printf("Arena %zu MB, TSC tick %.3f ns\n\n", ARENA >> 20, ns_per_tick);
    bench_util(slots, max);
    bench_phase(slots, max);
    bench_speed();
    bench_mixed();
    int err = os_pages_free(slots, max * sizeof *slots);
    err |= os_pages_free(arena, ARENA);
    return err ? 1 : 0;
}
