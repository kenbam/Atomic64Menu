/**
 * @file strips.c
 * @brief Drawing pictures in strips that fit in the texture memory
 * @ingroup menu
 */

#include "strips.h"
#include "utils/utils.h"

#define TEXTURE_MEMORY  (4096)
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
    return TEXTURE_MEMORY / pitch;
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

void strips_draw_part (const surface_t *image, float x, float y, float scale_x, float scale_y, const area_t *clip) {
    // All of it is planned like by rdpq_tex_blit, or the filter would give other pixels.
    const int lines = TEXTURE_MEMORY / (((image->width * 2) + 7) & ~7);
    const int s0 = MAX(0, (int)((clip->x0 - x) / scale_x) - 1) & ~3, s1 = MIN(image->width, (int)((clip->x1 - x) / scale_x) + 2);
    rdpq_set_texture_image_raw(0, PhysicalAddr(image->buffer), surface_get_format(image), image->stride / 2, image->height);
    rdpq_set_tile(TILE0, surface_get_format(image), 0, (((s1 - s0) * 2) + 7) & ~7, NULL);
    const float x1 = x + (image->width * scale_x);
    for (int t = 0, next; t < image->height; t = next) {
        int from = MAX(t - 1, 0), to = MIN(from + lines, image->height);
        next = to == image->height ? to : to - 1;
        float y0 = y + (t * scale_y), y1 = y + (next * scale_y);
        if (y1 <= clip->y0 || y0 >= clip->y1) {
            continue;
        }
        rdpq_load_tile(TILE0, s0, from, s1, to);
        float corners[4][5] = { { x, y0, 0, t, 1 }, { x1, y0, image->width, t, 1 }, { x1, y1, image->width, next, 1 }, { x, y1, 0, next, 1 } };
        rdpq_triangle(&TRIFMT_TEX, corners[0], corners[1], corners[2]);
        rdpq_triangle(&TRIFMT_TEX, corners[0], corners[2], corners[3]);
    }
}
