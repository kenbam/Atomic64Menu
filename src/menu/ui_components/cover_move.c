/**
 * @file cover_move.c
 * @brief Moves the cover of a game between its tile in the grid and its page
 * @ingroup ui_components
 *
 * Both views work as usual from their first frame, only the cover arrives a little later.
 */

#include "../ui_components.h"

#define MOVE_US     (180 * 1000)

static bool moving = false;
static uint64_t start_us;       // 0 until the first frame, which can take a while
static component_rect_t start;
static surface_t *cover = NULL;

void ui_components_cover_move_start (surface_t *image, component_rect_t from) {
    moving = true;
    start_us = 0;
    start = from;
    cover = image;
}

void ui_components_cover_move_stop (void) {
    moving = false;
    cover = NULL;
}

surface_t *ui_components_cover_move_get_image (void) {
    return cover;
}

bool ui_components_cover_move_update (component_rect_t *place) {
    if (!moving) {
        return false;
    }
    uint64_t now = get_ticks_us();
    if (start_us == 0) {
        start_us = now;
    }
    if (now - start_us >= MOVE_US) {
        moving = false;
        return false;
    }
    // Fast at first, slow at the end
    float left = 1.0f - ((float)(now - start_us) / MOVE_US);
    left = left * left * left;
    place->x += (start.x - place->x) * left;
    place->y += (start.y - place->y) * left;
    place->width += (start.width - place->width) * left;
    place->height += (start.height - place->height) * left;
    return true;
}

void ui_components_image_draw_scaled (surface_t *image, component_rect_t place) {
    rdpq_mode_push();
        rdpq_set_mode_standard();
        rdpq_mode_combiner(RDPQ_COMBINER_TEX);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_tex_blit(image, place.x, place.y, &(rdpq_blitparms_t) {
            .scale_x = place.width / image->width,
            .scale_y = place.height / image->height,
        });
    rdpq_mode_pop();
}
