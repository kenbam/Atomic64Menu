#ifndef MENU_NATIVE_IMAGE_H__
#define MENU_NATIVE_IMAGE_H__

#include <libdragon.h>
#include <stdbool.h>
#include <stdio.h>

#include "flashcart/async_file.h"

/** Bytes in front of the pixels in the file. */
#define NATIVE_IMAGE_HEADER_SIZE    (16)

typedef enum {
    NATIVE_IMAGE_OK = 0,
    NATIVE_IMAGE_ERR_INVALID_ARGUMENT,
    NATIVE_IMAGE_ERR_OUT_OF_MEMORY,
    NATIVE_IMAGE_ERR_SIDECAR_MISSING,
    NATIVE_IMAGE_ERR_OPEN_FAILED,
    NATIVE_IMAGE_ERR_READ_HEADER_FAILED,
    NATIVE_IMAGE_ERR_INVALID_HEADER,
    NATIVE_IMAGE_ERR_BUFFER_ALLOC_FAILED,
    NATIVE_IMAGE_ERR_SIZE_MISMATCH,
    NATIVE_IMAGE_ERR_READ_DATA_FAILED,
} native_image_error_t;

/**
 * @brief Read raw pixels into an image, starting at a byte offset in its buffer.
 *
 * The file must be unbuffered (setbuf NULL): stdio otherwise reads 1 KiB per SD
 * command. Also writes the pixels back from the CPU cache.
 *
 * @return true on success, false on a short read
 */
bool native_image_read_pixels(FILE *f, surface_t *image, size_t offset, size_t size);

/**
 * @brief Open an image and check its header.
 *
 * @param async As for native_image_open().
 * @return The unbuffered file, positioned at the first pixel, or NULL.
 */
FILE *native_image_open_header(const char *path, int max_width, int max_height, int *width, int *height, async_file_t *async);

/** @brief Get the size of an image from the first NATIVE_IMAGE_HEADER_SIZE bytes of its file. Returns false if they are damaged. */
bool native_image_read_header(const uint8_t *bytes, int max_width, int max_height, int *width, int *height);

/**
 * @brief Open an image, check its header and allocate the surface.
 *
 * @param image Set to the new, still blank image. The caller owns it.
 * @param async Set up to read the pixels in the background, or NULL.
 * @return The unbuffered file, positioned at the first pixel, or NULL.
 */
FILE *native_image_open(const char *path, int max_width, int max_height, surface_t **image, async_file_t *async);

/** @brief Name of the image next to a PNG. The caller frees it. */
char *native_image_make_sidecar_path(const char *source_path, const char *sidecar_extension);

FILE *native_image_open_sidecar(const char *source_path, const char *sidecar_extension, int max_width, int max_height, surface_t **image, async_file_t *async);

/** @brief Write an RGBA16 image. A file at `path` is only replaced once the new one is complete. */
bool native_image_save(const char *path, const surface_t *image);

surface_t *native_image_load_rgba16_file(const char *path, int max_width, int max_height);
surface_t *native_image_load_sidecar_rgba16(const char *source_path, const char *sidecar_extension, int max_width, int max_height);
bool native_image_sidecar_exists(const char *source_path, const char *sidecar_extension);
native_image_error_t native_image_get_last_error(void);
void native_image_set_last_error(native_image_error_t err);
const char *native_image_error_string(native_image_error_t err);

#endif
