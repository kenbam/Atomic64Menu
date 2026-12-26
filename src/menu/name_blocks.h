/**
 * @file name_blocks.h
 * @brief The names of a list, in a few pieces of memory
 * @ingroup menu
 *
 * A piece for each name would stay between the covers, and no large piece of memory would ever get free again.
 */

#ifndef NAME_BLOCKS_H__
#define NAME_BLOCKS_H__

#include <stddef.h>

typedef struct name_block name_block_t;

/** @brief Copy a name to the blocks. Starts with NULL. Returns NULL without memory. */
char *name_blocks_add (name_block_t **blocks, const char *name);

/** @brief Free all names. */
void name_blocks_free (name_block_t **blocks);

/** @brief The memory that they take. */
size_t name_blocks_size (const name_block_t *blocks);

#endif
