/**
 * @file image_bands.c
 * @brief A large native image in pieces
 * @ingroup menu
 */

#include <stdlib.h>
#include <libdragon.h>

#include "image_bands.h"
#include "native_image.h"
#include "utils/utils.h"

static int count_bands (int height) {
    return (height + IMAGE_BAND_HEIGHT - 1) / IMAGE_BAND_HEIGHT;
}

void image_bands_free (image_bands_t *image) {
    for (int i = 0; image && i < count_bands(image->height); i++) {
        surface_free(&image->bands[i]);
    }
    free(image);
}

static image_bands_t *alloc_bands (int width, int height, int keep_free) {
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    if (heap.total - heap.used < (width * height * 2) + keep_free) {
        return NULL;
    }
    int count = count_bands(height);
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

image_bands_t *image_bands_load (const char *path, int max_width, int max_height, int keep_free) {
    int width, height;
    FILE *file = native_image_open_header(path, max_width, max_height, &width, &height);
    if (!file) {
        return NULL;
    }
    image_bands_t *image = alloc_bands(width, height, keep_free);
    native_image_error_t error = image ? NATIVE_IMAGE_OK : NATIVE_IMAGE_ERR_BUFFER_ALLOC_FAILED;
    for (int i = 0; image && i < count_bands(height); i++) {
        surface_t *band = &image->bands[i];
        if (!native_image_read_pixels(file, band, 0, band->height * band->stride)) {
            image_bands_free(image);
            image = NULL;
            error = NATIVE_IMAGE_ERR_READ_DATA_FAILED;
        }
    }
    fclose(file);
    native_image_set_last_error(error);
    return image;
}
