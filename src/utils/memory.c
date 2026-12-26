/**
 * @file memory.c
 * @brief Whether there is memory left
 * @ingroup menu
 */

#include <stdlib.h>

#include "memory.h"

bool memory_is_free (size_t bytes) {
    void *volatile piece = malloc(bytes);   // volatile, or the compiler removes both calls
    free(piece);
    return piece != NULL;
}
