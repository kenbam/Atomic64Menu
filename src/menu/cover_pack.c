/**
 * @file cover_pack.c
 * @brief All covers for the grid view in one file, so that showing one takes a single read
 * @ingroup menu
 *
 * The file has a header, an index sorted by key, and the pixels. All numbers are big endian.
 */

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "cover_pack.h"
#include "native_image.h"
#include "utils/fs.h"
#include "utils/hash.h"

#define PACK_FILE       "menu/covers.pack"
#define PACK_MAGIC      (0x43565031)    /**< "CVP1" */
#define MAX_COVERS      (16384)

typedef struct {
    uint32_t magic;
    uint32_t count;
} header_t;

typedef struct {
    uint64_t key;       /**< FNV-1a of the lower case path from the root of the card */
    uint32_t offset;
    uint16_t width;
    uint16_t height;
} cover_t;

static FILE *file = NULL;
static cover_t *covers = NULL;
static uint32_t cover_count = 0;
static bool opened = false;

static uint64_t make_key (const char *path) {
    path = strip_fs_prefix((char *)path);
    while (*path == '/') {
        path++;
    }
    uint64_t key = FNV1A_64_OFFSET_BASIS;
    for (; *path; path++) {
        uint8_t c = (*path >= 'A' && *path <= 'Z') ? *path + ('a' - 'A') : *path;
        key = fnv1a64_buf_update(key, &c, 1);
    }
    return key;
}

void cover_pack_open (const char *storage_prefix) {
    if (opened) {
        return;
    }
    opened = true;

    char path[64];
    snprintf(path, sizeof(path), "%s%s", storage_prefix, PACK_FILE);
    file = fopen(path, "rb");
    if (!file) {
        return;
    }
    setbuf(file, NULL);

    header_t header;
    bool ok = fread(&header, sizeof(header), 1, file) == 1 && header.magic == PACK_MAGIC && header.count <= MAX_COVERS;
    if (ok) {
        covers = malloc(header.count * sizeof(*covers));
        ok = covers && fread(covers, sizeof(*covers), header.count, file) == header.count;
    }
    if (!ok) {
        cover_pack_close();
        opened = true;
        return;
    }
    cover_count = header.count;
}

static int compare_keys (const void *a, const void *b) {
    uint64_t key = *(const uint64_t *)a;
    uint64_t other = ((const cover_t *)b)->key;
    return (key > other) - (key < other);
}

surface_t *cover_pack_load (const char *rom_path) {
    if (!file) {
        return NULL;
    }
    uint64_t key = make_key(rom_path);
    const cover_t *cover = bsearch(&key, covers, cover_count, sizeof(*covers), compare_keys);
    if (!cover || cover->width == 0 || cover->height == 0 || cover->width > COVER_PACK_WIDTH || cover->height > COVER_PACK_HEIGHT) {
        return NULL;
    }

    surface_t *image = malloc(sizeof(*image));
    if (!image) {
        return NULL;
    }
    *image = surface_alloc(FMT_RGBA16, cover->width, cover->height);
    if (!image->buffer || fseek(file, cover->offset, SEEK_SET) != 0
        || !native_image_read_pixels(file, image, 0, image->height * image->stride)) {
        surface_free(image);
        free(image);
        return NULL;
    }
    return image;
}

void cover_pack_close (void) {
    if (file) {
        fclose(file);
    }
    free(covers);
    file = NULL;
    covers = NULL;
    cover_count = 0;
    opened = false;
}
