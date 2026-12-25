#ifndef _WIN32
#define _GNU_SOURCE             /* MAP_ANONYMOUS, sched_setaffinity */
#endif
#include "util.h"

#include <stdio.h>

#ifdef _WIN32

#include <windows.h>

void *os_pages_alloc(size_t size)
{
    void *p = VirtualAlloc(NULL, size, MEM_RESERVE | MEM_COMMIT,
                           PAGE_READWRITE);
    if (p == NULL)
        fprintf(stderr, "VirtualAlloc: error %lu\n", GetLastError());
    return p;
}

int os_pages_free(void *p, size_t size)
{
    (void)size;
    if (VirtualFree(p, 0, MEM_RELEASE))
        return 0;
    fprintf(stderr, "VirtualFree: error %lu\n", GetLastError());
    return -1;
}

uint64_t os_time_ns(void)
{
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (uint64_t)((double)t.QuadPart * 1e9 / (double)f.QuadPart);
}

int os_pin_thread(void)
{
    if (SetThreadAffinityMask(GetCurrentThread(), 1u << 2) == 0 ||
        !SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS))
        return -1;
    return 0;
}

#else

#include <sched.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <time.h>

void *os_pages_alloc(size_t size)
{
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        perror("mmap");
        return NULL;
    }
    return p;
}

int os_pages_free(void *p, size_t size)
{
    if (munmap(p, size) == 0)
        return 0;
    perror("munmap");
    return -1;
}

uint64_t os_time_ns(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) {
        perror("clock_gettime");
        return 0;
    }
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

int os_pin_thread(void)
{
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(2, &set);
    if (sched_setaffinity(0, sizeof set, &set) != 0 ||
        setpriority(PRIO_PROCESS, 0, -10) != 0)
        return -1;
    return 0;
}

#endif
