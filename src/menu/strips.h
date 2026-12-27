/**
 * @file strips.h
 * @brief Drawing pictures in strips that fit in the texture memory
 * @ingroup menu
 *
 * rdpq_tex_blit does the same for any picture, but plans every strip again. That takes several times as long on the CPU.
 */

#ifndef STRIPS_H__
#define STRIPS_H__

#include <libdragon.h>

#include "damage.h"

/** @brief Whether the picture can be drawn with these functions. */
bool strips_can_draw (const surface_t *image);

/**
 * @brief Get ready to load parts of a picture into TILE0 with rdpq_load_tile.
 *
 * @param width The largest width of a part
 * @return How many lines of that width fit in the texture memory
 */
int strips_begin (const surface_t *image, int width);

/**
 * @brief Copy a part of a picture. The RDP has to be in copy mode.
 *
 * @param area Where to draw on the screen
 * @param s Column of the picture at the left edge of the area
 * @param t Line of the picture at the upper edge of the area
 */
void strips_copy (const surface_t *image, const area_t *area, int s, int t);

/** @brief Draw a whole picture at any size. The RDP has to be in standard mode. */
void strips_draw (const surface_t *image, float x0, float y0, float x1, float y1);

/**
 * @brief Draw what is in the clip of a picture with 16 bits per pixel, with the same pixels as rdpq_tex_blit with its filter.
 *
 * Only that part is loaded. The scissor has to be set to the clip.
 */
void strips_draw_part (const surface_t *image, float x, float y, float scale_x, float scale_y, const area_t *clip);

#endif /* STRIPS_H__ */
