/**
 * @file block_image.c
 * @brief Pictures with 16 colors for each 32 x 32 pixels
 * @ingroup menu
 */

#include <libdragon.h>

#include "block_image.h"
#include "utils/utils.h"

#define QUARTER     (BLOCK_IMAGE_SIZE / 2)
#define PITCH       (BLOCK_IMAGE_SIZE / 2)      // Bytes per line of a block in the texture memory

static void draw_strip (const block_image_part_t *it, const uint8_t *strip, int strip_y) {
    const uint16_t *palettes = (const uint16_t *)strip;
    const uint8_t *pixels = strip + BLOCK_IMAGE_PALETTE_BYTES(it->picture_width);
    float x_end = it->x + it->width, y_end = it->y + it->height;
    for (int block = (int)it->x / BLOCK_IMAGE_SIZE; block * BLOCK_IMAGE_SIZE < x_end; block++) {
        int block_x = block * BLOCK_IMAGE_SIZE;
        rdpq_tex_upload_tlut((uint16_t *)&palettes[block * BLOCK_IMAGE_COLORS], 0, BLOCK_IMAGE_COLORS);
        rdpq_set_texture_image_raw(0, PhysicalAddr(pixels), FMT_CI8, it->picture_width / 2, BLOCK_IMAGE_SIZE);
        rdpq_load_tile(TILE4, block_x / 2, 0, MIN(block_x + BLOCK_IMAGE_SIZE, it->picture_width) / 2, BLOCK_IMAGE_SIZE);
        for (int i = 0; i < 4; i++) {
            int x = block_x + (i % 2 * QUARTER), y = strip_y + (i / 2 * QUARTER);
            float x0 = MAX(x, it->x), y0 = MAX(y, it->y);
            float x1 = MIN(x + QUARTER, x_end), y1 = MIN(y + QUARTER, y_end);
            if (x0 < x1 && y0 < y1) {
                rdpq_texture_rectangle_scaled(TILE0 + i,
                    it->screen_x + ((x0 - it->x) * it->scale_x), it->screen_y + ((y0 - it->y) * it->scale_y),
                    it->screen_x + ((x1 - it->x) * it->scale_x), it->screen_y + ((y1 - it->y) * it->scale_y),
                    x0 - x, y0 - y, x1 - x, y1 - y);
            }
        }
    }
}

void block_image_draw (const block_image_part_t *part) {
    rdpq_mode_tlut(TLUT_RGBA16);
    for (int i = 0; i < 4; i++) {
        int address = (i % 2 * QUARTER / 2) + (i / 2 * QUARTER * PITCH);
        rdpq_set_tile(TILE0 + i, FMT_CI4, address, PITCH, &(rdpq_tileparms_t) { .palette = i });
        rdpq_set_tile_size(TILE0 + i, 0, 0, QUARTER, QUARTER);
    }
    rdpq_set_tile(TILE4, FMT_CI8, 0, PITCH, NULL);
    int strip_bytes = BLOCK_IMAGE_STRIP_BYTES(part->picture_width);
    for (int y = (int)part->y / BLOCK_IMAGE_SIZE * BLOCK_IMAGE_SIZE; y < part->y + part->height; y += BLOCK_IMAGE_SIZE) {
        draw_strip(part, part->strips + ((y - part->first_line) / BLOCK_IMAGE_SIZE * strip_bytes), y);
    }
}
