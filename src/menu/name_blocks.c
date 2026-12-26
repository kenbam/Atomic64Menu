/**
 * @file name_blocks.c
 * @brief The names of a list, in a few pieces of memory
 * @ingroup menu
 */

#include <stdlib.h>
#include <string.h>

#include "name_blocks.h"

#define TEXT_BYTES  (4000)

struct name_block {
    name_block_t *next;
    size_t used, size;
    char text[];
};

char *name_blocks_add (name_block_t **blocks, const char *name) {
    size_t size = strlen(name) + 1;
    name_block_t *block = *blocks;
    if (!block || block->size - block->used < size) {
        size_t text_size = size > TEXT_BYTES ? size : TEXT_BYTES;
        block = malloc(sizeof(*block) + text_size);
        if (!block) {
            return NULL;
        }
        *block = (name_block_t) { .next = *blocks, .size = text_size };
        *blocks = block;
    }
    char *copy = memcpy(block->text + block->used, name, size);
    block->used += size;
    return copy;
}

void name_blocks_free (name_block_t **blocks) {
    while (*blocks) {
        name_block_t *next = (*blocks)->next;
        free(*blocks);
        *blocks = next;
    }
}

size_t name_blocks_size (const name_block_t *blocks) {
    size_t size = 0;
    for (; blocks; blocks = blocks->next) {
        size += sizeof(*blocks) + blocks->size;
    }
    return size;
}
