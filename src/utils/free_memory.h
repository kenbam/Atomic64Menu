/**
 * @file free_memory.h
 * @brief How much of the heap is left
 * @ingroup utils
 */

#ifndef UTILS_FREE_MEMORY_H__
#define UTILS_FREE_MEMORY_H__

#include <stddef.h>

#include <libdragon.h>

static inline size_t free_memory (void) {
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    return heap.total - heap.used;
}

#endif
