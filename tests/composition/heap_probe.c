// SPDX-License-Identifier: MIT

/* GNU ld redirects external allocator references from the linked objects.
 * Link the workload's main as exercise() so the same source serves both builds. */
#include <stddef.h>
#include <stdio.h>

void *__real_malloc(size_t size);
void *__real_calloc(size_t count, size_t size);
void *__real_realloc(void *ptr, size_t size);
void __real_free(void *ptr);

static size_t allocations, releases;

void *__wrap_malloc(size_t size)
{
    ++allocations;
    return __real_malloc(size);
}

void *__wrap_calloc(size_t count, size_t size)
{
    ++allocations;
    return __real_calloc(count, size);
}

void *__wrap_realloc(void *ptr, size_t size)
{
    ++allocations;
    return __real_realloc(ptr, size);
}

void __wrap_free(void *ptr)
{
    ++releases;
    __real_free(ptr);
}

size_t heap_calls(void)
{
    return allocations + releases;
}

int exercise(void);

int main(void)
{
    if (exercise() != 0)
        return 1;
    printf("allocation requests %zu releases %zu\n", allocations, releases);
#ifdef TEST_DOCUMENT
    return allocations == 0 || releases != allocations;
#else
    return heap_calls() != 0;
#endif
}
