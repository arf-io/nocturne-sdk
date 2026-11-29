#ifndef NOCTURNE_INTERNAL_HEAP_H
#define NOCTURNE_INTERNAL_HEAP_H

#include "allocator.h"
#include <string.h>

/* Size-prefixed blocks for modules that grow and free many small buffers
 * through a caller allocator that needs exact release sizes. */
enum { NT_HEAP_HEADER = 16 };

static inline void *nt_heap_alloc(const NtAllocator *allocator, size_t bytes)
{
    if (bytes > SIZE_MAX - NT_HEAP_HEADER) return NULL;
    const size_t total = bytes + NT_HEAP_HEADER;
    char *block = (char *)nt_allocate(allocator, total, NT_HEAP_HEADER);
    if (!block) return NULL;
    memcpy(block, &total, sizeof total);
    return block + NT_HEAP_HEADER;
}

static inline void *nt_heap_zalloc(const NtAllocator *allocator, size_t bytes)
{
    void *p = nt_heap_alloc(allocator, bytes);
    if (p) memset(p, 0, bytes);
    return p;
}

static inline size_t nt_heap_size(const void *address)
{
    size_t total;
    memcpy(&total, (const char *)address - NT_HEAP_HEADER, sizeof total);
    return total - NT_HEAP_HEADER;
}

static inline void nt_heap_free(const NtAllocator *allocator, void *address)
{
    if (!address) return;
    char *block = (char *)address - NT_HEAP_HEADER;
    size_t total;
    memcpy(&total, block, sizeof total);
    nt_release(allocator, block, total, NT_HEAP_HEADER);
}

/* A stored allocator passed back to a public constructor. */
static inline const NtAllocator *nt_allocator_arg(const NtAllocator *allocator)
{
    return allocator->allocate ? allocator : NULL;
}

/* Grow or shrink, keeping the common prefix. NULL on failure leaves the old block. */
static inline void *nt_heap_resize(const NtAllocator *allocator, void *address, size_t bytes)
{
    void *next = nt_heap_alloc(allocator, bytes);
    if (!next) return NULL;
    if (address) {
        const size_t old = nt_heap_size(address);
        memcpy(next, address, old < bytes ? old : bytes);
        nt_heap_free(allocator, address);
    }
    return next;
}

static inline char *nt_heap_strndup(const NtAllocator *allocator, const char *text, size_t length)
{
    char *copy = (char *)nt_heap_alloc(allocator, length + 1);
    if (!copy) return NULL;
    if (length) memcpy(copy, text, length);
    copy[length] = 0;
    return copy;
}

#endif
