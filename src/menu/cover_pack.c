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
#include "flashcart/background_load.h"
#include "flashcart/rom_preload.h"
#include "flashcart/sector_cache.h"
#include "native_image.h"
#include "path.h"
#include "utils/fs.h"
#include "utils/utils.h"

#define PACK_FILE       "menu/covers.pack"
#define PACK_MAGIC      (0x43565031)    /**< "CVP1" */
#define MAX_COVERS      (16384)
#define MAX_LOAD_SIZE   (24 * 1024 * 1024)      /**< The rest of the cartridge memory is for the next game */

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
static background_load_t load;                  // The whole file, into cartridge memory
static const surface_t *last_loaded = NULL;     // Only this one can still be on its way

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

    static uint32_t memory = 0;
    static uint32_t memory_size = 0;
    if (!memory) {
        memory_size = MIN(ALIGN(file_get_size(path), KiB(64)), MAX_LOAD_SIZE);
        memory = background_read_is_available() ? rom_preload_reserve(memory_size) : 0;
    }
    if (memory) {
        background_load_open(&load, path, memory, 0, memory_size, false);
    }
}

void cover_pack_poll (void) {
    if (load.active) {
        background_load_poll(&load);
    }
}

static int compare_keys (const void *a, const void *b) {
    uint64_t key = *(const uint64_t *)a;
    uint64_t other = ((const cover_t *)b)->key;
    return (key > other) - (key < other);
}

/** Covers arrive one after the other, so cover_pack_wait() only has to know the last one. */
static void start_dma (surface_t *image, uintptr_t address, size_t size) {
    dma_wait();
    dma_read_raw_async(image->buffer, address, size);
}

/** Read pixels from the file. The last part is a DMA that runs while the menu draws. */
static bool read_pixels (surface_t *image, uint32_t offset, size_t size) {
    if (offset % FS_SECTOR_SIZE == 0 && background_load_has(&load, offset, size)) {
        start_dma(image, load.address + offset, size);
        return true;
    }
    if (fseek(file, offset, SEEK_SET) != 0) {
        return false;
    }
    void *transfer = sector_cache_get_transfer_memory();
    if (!transfer) {
        return native_image_read_pixels(file, image, 0, size);
    }
    if (fread(transfer, 1, size, file) != size) {
        return false;
    }
    start_dma(image, (uintptr_t)transfer, size);
    return true;
}

static const cover_t *find_cover (const char *rom_path) {
    if (!file) {
        return NULL;
    }
    uint64_t key = path_make_key(rom_path);
    const cover_t *cover = bsearch(&key, covers, cover_count, sizeof(*covers), compare_keys);
    bool valid = cover && cover->width > 0 && cover->height > 0 && cover->width <= COVER_PACK_WIDTH && cover->height <= COVER_PACK_HEIGHT;
    return valid ? cover : NULL;
}

bool cover_pack_has (const char *rom_path) {
    return find_cover(rom_path) != NULL;
}

surface_t *cover_pack_load (const char *rom_path) {
    const cover_t *cover = find_cover(rom_path);
    if (!cover) {
        return NULL;
    }

    surface_t *image = malloc(sizeof(*image));
    if (!image) {
        return NULL;
    }
    // Whole sectors, as they are in the file. Reading a part of the last one takes a second command.
    int stride = cover->width * sizeof(uint16_t);
    int size = ALIGN(cover->height * stride, FS_SECTOR_SIZE);
    *image = surface_alloc(FMT_RGBA16, cover->width, (size + stride - 1) / stride);
    image->height = cover->height;
    if (!image->buffer || !read_pixels(image, cover->offset, size)) {
        surface_free(image);
        free(image);
        return NULL;
    }
    last_loaded = image;
    return image;
}

void cover_pack_wait (const surface_t *cover) {
    if (cover && cover == last_loaded) {
        dma_wait();
        last_loaded = NULL;
    }
}

void cover_pack_close (void) {
    background_load_forget(&load);
    if (file) {
        fclose(file);
    }
    free(covers);
    file = NULL;
    covers = NULL;
    cover_count = 0;
    opened = false;
}
