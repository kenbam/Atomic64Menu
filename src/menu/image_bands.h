/**
 * @file image_bands.h
 * @brief A large RGBA16 image in pieces, because the free memory is rarely in one piece
 * @ingroup menu
 */

#ifndef IMAGE_BANDS_H__
#define IMAGE_BANDS_H__

#include <surface.h>

typedef struct {
    int width, height;
    int count, band_height;
    surface_t bands[];      /**< Each has `band_height` lines, the last one what is left. */
} image_bands_t;

/**
 * @brief Allocate an image. The bands are as large as one read in the background can be, or smaller if they don't fit.
 *
 * @param keep_free Fail if less memory than this would be left.
 */
image_bands_t *image_bands_alloc (int width, int height, int keep_free);

/** @brief The RDP has to be done with it. NULL is fine. */
void image_bands_free (image_bands_t *image);

#endif /* IMAGE_BANDS_H__ */
