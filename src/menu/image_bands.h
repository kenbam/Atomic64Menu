/**
 * @file image_bands.h
 * @brief A large native image in pieces, because the free memory is rarely in one piece
 * @ingroup menu
 */

#ifndef IMAGE_BANDS_H__
#define IMAGE_BANDS_H__

#include <surface.h>

#define IMAGE_BAND_HEIGHT   (16)

typedef struct {
    int width, height;
    surface_t bands[];      /**< Each has IMAGE_BAND_HEIGHT lines, the last one what is left. */
} image_bands_t;

/**
 * @brief Load an RGBA16 image.
 *
 * @param keep_free Fail if less memory than this would be left.
 * @return NULL on failure, see native_image_get_last_error().
 */
image_bands_t *image_bands_load (const char *path, int max_width, int max_height, int keep_free);

/** @brief The RDP has to be done with it. NULL is fine. */
void image_bands_free (image_bands_t *image);

#endif /* IMAGE_BANDS_H__ */
