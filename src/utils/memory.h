/**
 * @file memory.h
 * @brief Whether there is memory left
 * @ingroup menu
 */

#ifndef MEMORY_H__
#define MEMORY_H__

#include <stdbool.h>
#include <stddef.h>

/** @brief Whether malloc can give this many bytes in one piece. The total of the free memory says less, it can be in many pieces. */
bool memory_is_free (size_t bytes);

/** @brief The same for many allocations of up to piece_bytes each. */
bool memory_is_free_in_pieces (size_t bytes, size_t piece_bytes);

/** @brief How many bytes are free in total. */
size_t memory_left (void);

#endif
