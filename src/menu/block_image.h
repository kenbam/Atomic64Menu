/**
 * @file block_image.h
 * @brief Pictures with 16 colors for each 32 x 32 pixels, which keep small text sharp in a quarter of the memory
 * @ingroup menu
 *
 * A picture is stored in strips of blocks with 64 x 64 pixels. A strip starts with 4 palettes of 16 colors for each block, one for each
 * quarter. The pixels of the whole strip follow, 4 bits each. The last strip is complete too.
 */

#ifndef BLOCK_IMAGE_H__
#define BLOCK_IMAGE_H__

#include <stdint.h>

#define BLOCK_IMAGE_SIZE        (64)
#define BLOCK_IMAGE_COLORS      (4 * 16)

/** The width in these is a multiple of 16. */
#define BLOCK_IMAGE_PALETTE_BYTES(width) \
    (((width) + BLOCK_IMAGE_SIZE - 1) / BLOCK_IMAGE_SIZE * BLOCK_IMAGE_COLORS * (int)sizeof(uint16_t))
#define BLOCK_IMAGE_STRIP_BYTES(width) (BLOCK_IMAGE_PALETTE_BYTES(width) + ((width) / 2 * BLOCK_IMAGE_SIZE))

/** A part of a picture, and where it is on the screen. */
typedef struct {
    const uint8_t *strips;
    int picture_width;              /**< A multiple of 16 */
    int first_line;                 /**< Of the first strip in the memory */
    float x, y, width, height;      /**< In the picture */
    float scale_x, scale_y;
    float screen_x, screen_y;
} block_image_part_t;

/** @brief Draw it with the mode that is set, with or without a filter. */
void block_image_draw (const block_image_part_t *part);

#endif
