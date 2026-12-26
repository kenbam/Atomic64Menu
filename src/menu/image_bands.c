/**
 * @file image_bands.c
 * @brief A large RGBA16 image in pieces
 * @ingroup menu
 */

#include <stdlib.h>

#include "flashcart/background_read.h"
#include "image_bands.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define BAND_SIZE_MAX   (BACKGROUND_READ_COPY_SIZE - 1024)  // The first and last sector of a read are not used completely
#define BAND_SIZE_MIN   (16 * 1024)

void image_bands_free (image_bands_t *image) {
    for (int i = 0; image && i < image->count; i++) {
        surface_free(&image->bands[i]);
    }
    free(image);
}

static image_bands_t *alloc_with (int width, int height, int band_height) {
    int count = (height + band_height - 1) / band_height;
    image_bands_t *image = calloc(1, sizeof(*image) + (count * sizeof(surface_t)));
    if (!image) {
        return NULL;
    }
    *image = (image_bands_t) { .width = width, .height = height, .count = count, .band_height = band_height };
    for (int i = 0; i < count; i++) {
        image->bands[i] = surface_alloc(FMT_RGBA16, width, MIN(band_height, height - (i * band_height)));
        if (!image->bands[i].buffer) {
            image_bands_free(image);
            return NULL;
        }
    }
    return image;
}

image_bands_t *image_bands_alloc (int width, int height, int keep_free) {
    if (memory_left() < (size_t)((width * height * 2) + keep_free)) {
        return NULL;
    }
    image_bands_t *image = NULL;
    for (int size = BAND_SIZE_MAX; !image && size >= BAND_SIZE_MIN; size /= 2) {
        image = alloc_with(width, height, size / (width * 2));
    }
    return image;
}
