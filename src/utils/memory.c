/**
 * @file memory.c
 * @brief Whether there is memory left
 * @ingroup menu
 */

#include <stdlib.h>

#include <libdragon.h>

#include "memory.h"

#define PIECE_BYTES (128 * 1024)

bool memory_is_free (size_t bytes) {
    void *volatile piece = malloc(bytes);   // volatile, or the compiler removes both calls
    free(piece);
    return piece != NULL;
}

bool memory_is_free_in_pieces (size_t bytes) {
    void **last = NULL;     // Each piece has the address of the one before
    size_t found = 0;
    while (found < bytes) {
        void **piece = malloc(PIECE_BYTES);
        if (!piece) {
            break;
        }
        *piece = last;
        last = piece;
        found += PIECE_BYTES;
    }
    while (last) {
        void **before = *last;
        free(last);
        last = before;
    }
    return found >= bytes;
}

size_t memory_left (void) {
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    return heap.total - heap.used;
}
