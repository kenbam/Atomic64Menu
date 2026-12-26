/**
 * @file image_bands.c
 * @brief A large native image in pieces
 * @ingroup menu
 */

#include <stdlib.h>
#include <libdragon.h>

#include "image_bands.h"
#include "utils/memory.h"
#include "utils/utils.h"

int image_bands_count (const image_bands_t *image) {
    return (image->height + IMAGE_BAND_HEIGHT - 1) / IMAGE_BAND_HEIGHT;
}

void image_bands_free (image_bands_t *image) {
    for (int i = 0; image && i < image_bands_count(image); i++) {
        surface_free(&image->bands[i]);
    }
    free(image);
}

image_bands_t *image_bands_alloc (int width, int height, int keep_free) {
    if (memory_left() < (size_t)((width * height * 2) + keep_free)) {
        return NULL;
    }
    int count = (height + IMAGE_BAND_HEIGHT - 1) / IMAGE_BAND_HEIGHT;
    image_bands_t *image = calloc(1, sizeof(*image) + (count * sizeof(surface_t)));
    if (!image) {
        return NULL;
    }
    image->width = width;
    image->height = height;
    for (int i = 0; i < count; i++) {
        image->bands[i] = surface_alloc(FMT_RGBA16, width, MIN(IMAGE_BAND_HEIGHT, height - (i * IMAGE_BAND_HEIGHT)));
        if (!image->bands[i].buffer) {
            image_bands_free(image);
            return NULL;
        }
    }
    return image;
}
