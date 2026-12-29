/**
 * @file strips.c
 * @brief Drawing pictures in strips that fit in the texture memory
 * @ingroup menu
 */

#include "strips.h"
#include "utils/utils.h"

#define TEXTURE_MEMORY  (4096)
#define TEXTURE_LINES   (256)       // A console puts the next ones over the first. The emulator doesn't.
#define PIXELS_MAX       (1024)

bool strips_can_draw (const surface_t *image) {
    // The emulator draws such a picture, a console may not.
    assertf(PhysicalAddr(image->buffer) % 8 == 0, "A picture must begin at a multiple of 8, not at %p", image->buffer);
    return surface_get_format(image) == FMT_RGBA16 && image->width <= PIXELS_MAX && image->height <= PIXELS_MAX &&
        image->stride <= PIXELS_MAX * 2 && image->width * 2 <= TEXTURE_MEMORY / 2 && PhysicalAddr(image->buffer) % 8 == 0;
}

int strips_begin (const surface_t *image, int width) {
    int pitch = ((width * 2) + 7) & ~7;
    rdpq_set_texture_image_raw(0, PhysicalAddr(image->buffer), FMT_RGBA16, image->stride / 2, image->height);
    rdpq_set_tile(TILE0, FMT_RGBA16, 0, pitch, NULL);
    return MIN(TEXTURE_MEMORY / pitch, TEXTURE_LINES);
}

void strips_copy (const surface_t *image, const area_t *area, int s, int t) {
    int width = area->x1 - area->x0;
    int lines = strips_begin(image, width);
    for (int y = area->y0; y < area->y1; y += lines, t += lines) {
        int height = MIN(lines, area->y1 - y);
        rdpq_load_tile(TILE0, s, t, s + width, t + height);
        rdpq_texture_rectangle(TILE0, area->x0, y, area->x1, y + height, s, t);
    }
    rdpq_sync_pipe();       // See canvas_set_copy_mode()
}

void strips_draw (const surface_t *image, float x0, float y0, float x1, float y1) {
    // The filter needs one more line.
    int lines = strips_begin(image, image->width) - 1;
    float scale = (y1 - y0) / image->height;
    for (int t = 0; t < image->height; t += lines) {
        int end = MIN(t + lines, image->height);
        rdpq_load_tile(TILE0, 0, t, image->width, MIN(end + 1, image->height));
        rdpq_texture_rectangle_scaled(TILE0, x0, y0 + (t * scale), x1, y0 + (end * scale), 0, t, image->width, end);
    }
}
