/**
 * @file image_copy.h
 * @brief Commands that copy a part of an image to the screen
 * @ingroup menu
 */

#ifndef IMAGE_COPY_H__
#define IMAGE_COPY_H__

#include <surface.h>

#include "damage.h"

/** @brief Get how many bytes image_copy_put writes, a multiple of 16. */
int image_copy_get_size (const area_t *part);

/**
 * @brief Write commands for rdpq_exec, in a fraction of the time that rdpq_tex_blit takes.
 *
 * The RDP must be in copy mode, and the scissor must not cut off anything on the left.
 *
 * @param buffer    Aligned to 16 bytes. It must stay as it is until the RDP is done.
 * @param image     In FMT_RGBA16, with at most 1024 pixels in each direction
 * @param x         Of the left edge of the image on the screen
 * @param y         Of its upper edge
 * @param part      Of the screen, not empty and all inside the image
 */
void image_copy_put (void *buffer, const surface_t *image, int x, int y, const area_t *part);

#endif /* IMAGE_COPY_H__ */
