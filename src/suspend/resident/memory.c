/**
 * @file memory.c
 * @brief What the compiler and state.c need of the C library. It isn't there inside a game.
 * @ingroup suspend
 */

#include <string.h>

#include <stdint.h>


void *memcpy (void *restrict to, const void *restrict from, size_t size) {
    uint8_t *out = to;
    const uint8_t *in = from;
    while (size-- > 0) {
        *out++ = *in++;
    }
    return to;
}

void *memset (void *to, int value, size_t size) {
    uint8_t *out = to;
    while (size-- > 0) {
        *out++ = value;
    }
    return to;
}

int memcmp (const void *a, const void *b, size_t size) {
    const uint8_t *left = a, *right = b;
    for (; size > 0; size--, left++, right++) {
        if (*left != *right) {
            return *left - *right;
        }
    }
    return 0;
}
