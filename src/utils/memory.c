/**
 * @file memory.c
 * @brief Whether there is memory left
 * @ingroup menu
 */

#include <stdlib.h>

#include <libdragon.h>

#include "memory.h"

bool memory_is_free (size_t bytes) {
    void *volatile piece = malloc(bytes);   // volatile, or the compiler removes both calls
    free(piece);
    return piece != NULL;
}

size_t memory_left (void) {
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    return heap.total - heap.used;
}
