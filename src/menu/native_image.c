#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "canvas.h"
#include "native_image.h"
#include "utils/fs.h"

#define NATIVE_IMAGE_MAGIC (0x4E494D47u)
#define NATIVE_IMAGE_THUMBNAIL_MAGIC (0x42584154u) // Box art thumbnails of older menus
#define NATIVE_IMAGE_MAX_DIM 1024

typedef struct {
    uint32_t magic;
    uint32_t width;
    uint32_t height;
    uint32_t size;
} native_image_header_t;

_Static_assert(sizeof(native_image_header_t) == NATIVE_IMAGE_HEADER_SIZE, "native_image_header_t");

static native_image_error_t g_native_image_last_error = NATIVE_IMAGE_OK;

static uint32_t native_image_read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24)
        | ((uint32_t)p[1] << 16)
        | ((uint32_t)p[2] << 8)
        | (uint32_t)p[3];
}

void native_image_set_last_error(native_image_error_t err) {
    g_native_image_last_error = err;
}

native_image_error_t native_image_get_last_error(void) {
    return g_native_image_last_error;
}

const char *native_image_error_string(native_image_error_t err) {
    switch (err) {
        case NATIVE_IMAGE_OK:
            return "ok";
        case NATIVE_IMAGE_ERR_INVALID_ARGUMENT:
            return "invalid argument";
        case NATIVE_IMAGE_ERR_OUT_OF_MEMORY:
            return "out of memory";
        case NATIVE_IMAGE_ERR_SIDECAR_MISSING:
            return "native file missing";
        case NATIVE_IMAGE_ERR_OPEN_FAILED:
            return "open failed";
        case NATIVE_IMAGE_ERR_READ_HEADER_FAILED:
            return "header read failed";
        case NATIVE_IMAGE_ERR_INVALID_HEADER:
            return "invalid header";
        case NATIVE_IMAGE_ERR_BUFFER_ALLOC_FAILED:
            return "surface allocation failed";
        case NATIVE_IMAGE_ERR_SIZE_MISMATCH:
            return "payload size mismatch";
        case NATIVE_IMAGE_ERR_READ_DATA_FAILED:
            return "payload read failed";
        default:
            return "unknown error";
    }
}

static char *native_image_make_sidecar_path(const char *source_path, const char *sidecar_extension) {
    if (!source_path || !sidecar_extension || sidecar_extension[0] == '\0') {
        native_image_set_last_error(NATIVE_IMAGE_ERR_INVALID_ARGUMENT);
        return NULL;
    }

    size_t source_len = strlen(source_path);
    size_t ext_len = strlen(sidecar_extension);
    char *path = malloc(source_len + ext_len + 1);
    if (!path) {
        native_image_set_last_error(NATIVE_IMAGE_ERR_OUT_OF_MEMORY);
        return NULL;
    }

    memcpy(path, source_path, source_len);
    memcpy(path + source_len, sidecar_extension, ext_len);
    path[source_len + ext_len] = '\0';
    return path;
}

bool native_image_read_pixels(FILE *f, surface_t *image, size_t offset, size_t size) {
    // Surfaces are uncached, but SD reads go through DMA and memcpy on cached addresses.
    uint8_t *pixels = (uint8_t *)CachedAddr(image->buffer) + offset;
    bool ok = (fread(pixels, 1, size, f) == size);
    data_cache_hit_writeback_invalidate(pixels, size);
    return ok;
}

bool native_image_read_header(const uint8_t *bytes, int max_width, int max_height, int *width, int *height) {
    native_image_header_t header = {
        .magic = native_image_read_be32(&bytes[0]),
        .width = native_image_read_be32(&bytes[4]),
        .height = native_image_read_be32(&bytes[8]),
        .size = native_image_read_be32(&bytes[12]),
    };

    bool invalid = (header.magic != NATIVE_IMAGE_MAGIC && header.magic != NATIVE_IMAGE_THUMBNAIL_MAGIC)
        || (header.width == 0) || (header.height == 0)
        || (header.width > NATIVE_IMAGE_MAX_DIM) || (header.height > NATIVE_IMAGE_MAX_DIM)
        || (max_width > 0 && (int)header.width > max_width)
        || (max_height > 0 && (int)header.height > max_height);
    if (invalid || header.size != header.width * header.height * sizeof(uint16_t)) {
        native_image_set_last_error(invalid ? NATIVE_IMAGE_ERR_INVALID_HEADER : NATIVE_IMAGE_ERR_SIZE_MISMATCH);
        return false;
    }
    *width = header.width;
    *height = header.height;
    return true;
}

FILE *native_image_open_header(const char *path, int max_width, int max_height, int *width, int *height, async_file_t *async) {
    if (!path) {
        native_image_set_last_error(NATIVE_IMAGE_ERR_INVALID_ARGUMENT);
        return NULL;
    }

    native_image_set_last_error(NATIVE_IMAGE_OK);

    FILE *f = fopen(path, "rb");
    if (!f) {
        native_image_set_last_error(NATIVE_IMAGE_ERR_OPEN_FAILED);
        return NULL;
    }
    setbuf(f, NULL);

    uint8_t raw_header[sizeof(native_image_header_t)];
    if (fread(raw_header, sizeof(raw_header), 1, f) != 1) {
        native_image_set_last_error(feof(f) ? NATIVE_IMAGE_ERR_INVALID_HEADER : NATIVE_IMAGE_ERR_READ_HEADER_FAILED);
        fclose(f);
        return NULL;
    }

    if (!native_image_read_header(raw_header, max_width, max_height, width, height)) {
        fclose(f);
        return NULL;
    }
    if (async) {
        async_file_open(async, f, path);
    }
    return f;
}

FILE *native_image_open(const char *path, int max_width, int max_height, surface_t **out_image, async_file_t *async) {
    int width, height;
    FILE *f = native_image_open_header(path, max_width, max_height, &width, &height, async);
    if (!f) {
        return NULL;
    }

    surface_t *image = calloc(1, sizeof(surface_t));
    if (!image) {
        fclose(f);
        native_image_set_last_error(NATIVE_IMAGE_ERR_OUT_OF_MEMORY);
        return NULL;
    }

    *image = canvas_alloc_picture(width, height);
    if (!image->buffer) {
        free(image);
        fclose(f);
        native_image_set_last_error(NATIVE_IMAGE_ERR_BUFFER_ALLOC_FAILED);
        return NULL;
    }

    *out_image = image;
    return f;
}

FILE *native_image_open_sidecar(const char *source_path, const char *sidecar_extension, int max_width, int max_height, surface_t **image, async_file_t *async) {
    char *sidecar_path = native_image_make_sidecar_path(source_path, sidecar_extension);
    if (!sidecar_path) {
        return NULL;
    }
    FILE *f = native_image_open(sidecar_path, max_width, max_height, image, async);
    free(sidecar_path);
    return f;
}

surface_t *native_image_load_rgba16_file(const char *path, int max_width, int max_height) {
    surface_t *image = NULL;
    FILE *f = native_image_open(path, max_width, max_height, &image, NULL);
    if (!f) {
        return NULL;
    }

    if (!native_image_read_pixels(f, image, 0, (size_t)image->height * image->stride)) {
        surface_free(image);
        free(image);
        fclose(f);
        native_image_set_last_error(NATIVE_IMAGE_ERR_READ_DATA_FAILED);
        return NULL;
    }

    fclose(f);
    native_image_set_last_error(NATIVE_IMAGE_OK);
    return image;
}

bool native_image_save(const char *path, const surface_t *image) {
    char *temporary = NULL;
    if (asprintf(&temporary, "%s.tmp", path) < 0) {
        return false;
    }

    // The CPU is big endian, like the file.
    native_image_header_t header = {
        .magic = NATIVE_IMAGE_MAGIC,
        .width = image->width,
        .height = image->height,
        .size = image->height * image->stride,
    };
    FILE *f = file_recreate(temporary) ? fopen(temporary, "wb") : NULL;
    bool ok = (f != NULL);
    if (f) {
        setbuf(f, NULL);
        ok = fwrite(&header, sizeof(header), 1, f) == 1 && fwrite(image->buffer, header.size, 1, f) == 1;
        ok = (fclose(f) == 0) && ok;
    }
    ok = ok && file_rename(temporary, path);
    if (!ok) {
        file_delete(temporary);
    }
    free(temporary);
    return ok;
}

surface_t *native_image_load_sidecar_rgba16(const char *source_path, const char *sidecar_extension, int max_width, int max_height) {
    char *sidecar_path = native_image_make_sidecar_path(source_path, sidecar_extension);
    if (!sidecar_path) {
        return NULL;
    }

    surface_t *image = native_image_load_rgba16_file(sidecar_path, max_width, max_height);
    if (!image && native_image_get_last_error() == NATIVE_IMAGE_ERR_OPEN_FAILED) {
        native_image_set_last_error(NATIVE_IMAGE_ERR_SIDECAR_MISSING);
    }

    free(sidecar_path);
    return image;
}

bool native_image_sidecar_exists(const char *source_path, const char *sidecar_extension) {
    char *sidecar_path = native_image_make_sidecar_path(source_path, sidecar_extension);
    if (!sidecar_path) {
        return false;
    }

    bool exists = file_exists(sidecar_path);
    free(sidecar_path);
    return exists;
}
