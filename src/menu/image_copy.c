/**
 * @file image_copy.c
 * @brief Commands that copy a part of an image to the screen
 * @ingroup menu
 */

#include <rdk.h>

#include "image_copy.h"
#include "utils/utils.h"

#define SET_TEXTURE_IMAGE   (0xFD000000)
#define SET_TILE            (0xF5000000)
#define LOAD_TILE           (0xF4000000)
#define TEXTURE_RECTANGLE   (0xE4000000)
#define SYNC_LOAD           (0xE6000000)
#define SYNC_PIPE           (0xE7000000)
#define SYNC_TILE           (0xE8000000)
#define PIXELS_16_BIT       (2 << 19)
#define CLAMP               ((1 << 19) | (1 << 9))
#define COPY_STEP           (0x10000400)    // Four pixels at once, and one line
#define TEXTURE_WORDS       (512)           // Of 8 bytes
#define TEXTURE_LINES       (256)           // A console puts the next ones over the first. The emulator doesn't.

#define START_COMMANDS      (5)             // Of 8 bytes
#define STRIP_COMMANDS      (5)
#define END_COMMANDS        (1)             // And one more to fill the last 16 bytes

/** Of a line in the texture memory. */
static int get_words (const area_t *part) {
    return (part->x1 - part->x0 + 3) / 4;
}

/** How many fit in the texture memory. */
static int get_lines (const area_t *part) {
    return MIN(TEXTURE_WORDS / get_words(part), TEXTURE_LINES);
}

int image_copy_get_size (const area_t *part) {
    int lines = get_lines(part);
    int strips = (part->y1 - part->y0 + lines - 1) / lines;
    return ((START_COMMANDS + (strips * STRIP_COMMANDS) + END_COMMANDS + 1) / 2) * 16;
}

void image_copy_put (void *buffer, const surface_t *image, int x, int y, const area_t *part) {
    int size = image_copy_get_size(part);
    uint32_t *out = buffer;
    *out++ = SYNC_PIPE;
    *out++ = 0;
    *out++ = SYNC_LOAD;
    *out++ = 0;
    *out++ = SYNC_TILE;
    *out++ = 0;
    *out++ = SET_TEXTURE_IMAGE | PIXELS_16_BIT | ((image->stride / 2) - 1);
    *out++ = PhysicalAddr(image->buffer);
    *out++ = SET_TILE | PIXELS_16_BIT | (get_words(part) << 9);
    *out++ = CLAMP;

    int lines = get_lines(part);
    int x0 = part->x0, x1 = part->x1 - 1, s0 = x0 - x, s1 = x1 - x;
    for (int y0 = part->y0; y0 < part->y1; y0 += lines) {
        int y1 = MIN(y0 + lines, part->y1) - 1;
        *out++ = SYNC_LOAD;
        *out++ = 0;
        *out++ = SYNC_TILE;
        *out++ = 0;
        *out++ = LOAD_TILE | (s0 << 14) | ((y0 - y) << 2);
        *out++ = (s1 << 14) | ((y1 - y) << 2);
        *out++ = TEXTURE_RECTANGLE | (x1 << 14) | (y1 << 2);
        *out++ = (x0 << 14) | (y0 << 2);
        *out++ = (s0 << 21) | ((y0 - y) << 5);
        *out++ = COPY_STEP;
    }
    // The next scissor may only come when the last rectangle is finished.
    while (out < (uint32_t *)(buffer + size)) {
        *out++ = SYNC_PIPE;
        *out++ = 0;
    }
    data_cache_hit_writeback(buffer, size);
}
