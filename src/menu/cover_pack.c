/**
 * @file cover_pack.c
 * @brief All covers for the grid view in one file, so that showing one takes a single read
 * @ingroup menu
 *
 * The file has a header, an index sorted by key, and the pixels. All numbers are big endian.
 */

#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "cover_pack.h"
#include "flashcart/sector_cache.h"
#include "native_image.h"
#include "path.h"
#include "utils/fs.h"
#include "utils/utils.h"

#define PACK_FILE       "menu/covers.pack"
#define PACK_MAGIC      (0x43565031)    /**< "CVP1" */
#define MAX_COVERS      (16384)
#define RETRY_US        (100000)        /**< After a read error. Doubles each time. */
#define MAX_ERRORS      (6)             /**< In a row, about 6 seconds */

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

static bool opened = false;
static char pack_path[64] = "";         // Empty if there is no good pack
static FILE *file = NULL;
static cover_t *covers = NULL;          // The index, NULL until it is needed
static uint32_t cover_count = 0;
static int errors = 0;                  // In a row
static uint64_t failed_at = 0;
static const surface_t *last_loaded = NULL;     // Only this one can still be on its way

void cover_pack_open (const char *storage_prefix) {
    if (!opened) {
        opened = true;
        snprintf(pack_path, sizeof(pack_path), "%s%s", storage_prefix, PACK_FILE);
    }
}

/** Returns false if the file is missing or too short, then trying again is useless. */
static bool note_failure (void) {
    bool is_error = file ? !feof(file) : errno != ENOENT;
    if (file) {
        // FatFs refuses all reads after an error, until the file is opened again.
        fclose(file);
        file = NULL;
    }
    if (is_error) {
        errors += errors <= MAX_ERRORS ? 1 : 0;
        failed_at = get_ticks_us();
    }
    return is_error;
}

bool cover_pack_is_waiting (void) {
    return errors > 0 && errors <= MAX_ERRORS;
}

static void give_up (void) {
    cover_pack_close();
    opened = true;
}

/** Open the file, and read the index the first time. */
static bool open_pack (void) {
    if (file) {
        return true;
    }
    errno = 0;
    file = fopen(pack_path, "rb");
    if (file) {
        setbuf(file, NULL);
        if (covers) {
            return true;
        }
        header_t header;
        if (fread(&header, sizeof(header), 1, file) == 1) {
            bool valid = header.magic == PACK_MAGIC && header.count <= MAX_COVERS;
            covers = valid ? malloc(header.count * sizeof(*covers)) : NULL;
            if (!covers) {
                give_up();
                return false;
            }
            if (fread(covers, sizeof(*covers), header.count, file) == header.count) {
                cover_count = header.count;
                return true;
            }
            free(covers);
            covers = NULL;
        }
    }
    if (!note_failure()) {
        give_up();
    }
    return false;
}

static int compare_keys (const void *a, const void *b) {
    uint64_t key = *(const uint64_t *)a;
    uint64_t other = ((const cover_t *)b)->key;
    return (key > other) - (key < other);
}

/** Read pixels from the current position in the file. The last part is a DMA that runs while the menu draws. */
static bool read_pixels (surface_t *image, size_t size) {
    void *transfer = sector_cache_get_transfer_memory();
    if (!transfer) {
        return native_image_read_pixels(file, image, 0, size);
    }
    if (fread(transfer, 1, size, file) != size) {
        return false;
    }
    dma_read_raw_async(image->buffer, (uintptr_t)transfer, size);
    return true;
}

static bool must_wait (void) {
    return errors > 0 && get_ticks_us() - failed_at < (uint64_t)RETRY_US << (errors - 1);
}

surface_t *cover_pack_load (const char *rom_path) {
    if (!pack_path[0] || must_wait() || !open_pack()) {
        return NULL;
    }
    uint64_t key = path_make_key(rom_path);
    const cover_t *cover = bsearch(&key, covers, cover_count, sizeof(*covers), compare_keys);
    if (!cover || cover->width == 0 || cover->height == 0 || cover->width > COVER_PACK_WIDTH || cover->height > COVER_PACK_HEIGHT) {
        errors = 0;
        return NULL;
    }

    surface_t *image = malloc(sizeof(*image));
    if (!image) {
        errors = 0;
        return NULL;
    }
    // Whole sectors, as they are in the file. Reading a part of the last one takes a second command.
    int stride = cover->width * sizeof(uint16_t);
    int size = ALIGN(cover->height * stride, FS_SECTOR_SIZE);
    *image = surface_alloc(FMT_RGBA16, cover->width, (size + stride - 1) / stride);
    image->height = cover->height;
    bool loaded = image->buffer && fseek(file, cover->offset, SEEK_SET) == 0 && read_pixels(image, size);
    if (!loaded) {
        if (!image->buffer || !note_failure() || errors > MAX_ERRORS) {
            errors = 0;     // Go on with the next cover
        }
        surface_free(image);
        free(image);
        return NULL;
    }
    errors = 0;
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
    if (file) {
        fclose(file);
    }
    free(covers);
    file = NULL;
    covers = NULL;
    cover_count = 0;
    errors = 0;
    opened = false;
    pack_path[0] = '\0';
}
