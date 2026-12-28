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
#include <sys/stat.h>

#include <libdragon.h>

#include "menu_paths.h"
#include "cover_pack.h"
#include "flashcart/background_load.h"
#include "flashcart/rom_preload.h"
#include "flashcart/sector_cache.h"
#include "native_image.h"
#include "path.h"
#include "utils/fs.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define PACK_FILE       MENU_DIR "/covers.pack"
#define PACK_MAGIC      (0x43565031)    /**< "CVP1" */
#define MAX_COVERS      (16384)
#define RETRY_US        (100000)        /**< After a read error. Doubles each time. */
#define KEEP_FREE       (48 * 1024)     /**< libdragon stops the console when it gets no memory */
#define MAX_ERRORS      (6)             /**< In a row, about 6 seconds */
#define ROWS_PER_STEP (8)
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

static bool opened = false;
static char pack_path[64] = "";         // Empty if there is no good pack
static FILE *file = NULL;
static uint32_t file_size = 0;
static cover_t *covers = NULL;          // The index, NULL until it is needed
static uint32_t cover_count = 0;
static int errors = 0;                  // In a row
static uint64_t failed_at = 0;
static bool waiting = false;            // For the last cover
static bool missing = false;            // The last cover
static bool gave_up = false;            // The same, after read errors
static background_load_t load;                  // The whole file, into cartridge memory
static int load_errors = 0;
static uint64_t load_failed_at = 0;
static const surface_t *last_loaded = NULL;     // Only this one can still be on its way

void cover_pack_open (const char *storage_prefix) {
    if (!opened) {
        opened = true;
        snprintf(pack_path, sizeof(pack_path), "%s%s", storage_prefix, PACK_FILE);
    }
}

static void note_error (void) {
    errors += errors <= MAX_ERRORS ? 1 : 0;
    failed_at = get_ticks_us();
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
        note_error();
    }
    return is_error;
}

bool cover_pack_is_waiting (void) {
    return waiting;
}

bool cover_pack_is_missing (void) {
    return missing;
}

bool cover_pack_gave_up (void) {
    return gave_up;
}

bool cover_pack_is_gone (void) {
    return opened && !pack_path[0];
}

bool cover_pack_is_unreadable (void) {
    return errors > MAX_ERRORS;
}

static bool is_too_early (int error_count, uint64_t last_error) {
    return error_count > 0 && get_ticks_us() - last_error < (uint64_t)RETRY_US << (error_count - 1);
}

static void note_load_error (void) {
    load_errors++;
    load_failed_at = get_ticks_us();
}

static void start_background_load (void) {
    static uint32_t memory = 0;
    static uint32_t memory_size = 0;
    if (!memory) {
        memory_size = MIN(ALIGN(file_get_size(pack_path), KiB(64)), MAX_LOAD_SIZE);
        memory = background_read_is_available() ? rom_preload_reserve(memory_size) : 0;
    }
    if (memory && !background_load_open(&load, pack_path, memory, 0, memory_size, false)) {
        note_load_error();
    }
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
        struct stat st;
        file_size = fstat(fileno(file), &st) == 0 ? st.st_size : 0;
        if (covers) {
            return true;
        }
        header_t header;
        if (fread(&header, sizeof(header), 1, file) == 1) {
            bool valid = header.magic == PACK_MAGIC && header.count > 0 && header.count <= MAX_COVERS;
            if (!valid) {
                give_up();
                return false;
            }
            covers = malloc(header.count * sizeof(*covers));
            if (!covers) {
                // There may be memory for it later.
                fclose(file);
                file = NULL;
                note_error();
                return false;
            }
            if (fread(covers, sizeof(*covers), header.count, file) == header.count) {
                cover_count = header.count;
                errors = 0;
                if (load.end == 0) {
                    start_background_load();
                }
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

/** Starts again after a read error. */
bool cover_pack_poll (void) {
    if (load.active) {
        background_load_poll(&load);
        if (load.end == 0) {
            note_load_error();
        }
    } else if (load_errors > 0 && load_errors <= MAX_ERRORS && !is_too_early(load_errors, load_failed_at)) {
        start_background_load();
    }
    return load.active;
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

/** Only whole sectors can go into cartridge memory. FatFs copies the rest with the CPU, which stops the menu. */
static void *get_transfer_memory (uint32_t offset, size_t size) {
    bool is_whole = offset % FS_SECTOR_SIZE == 0 && offset <= file_size && size <= file_size - offset;
    return is_whole ? sector_cache_get_transfer_memory() : NULL;
}

/** Read pixels from the file. The last part is a DMA that runs while the menu draws. */
static bool read_pixels (surface_t *image, uint32_t offset, size_t size, bool in_cartridge) {
    if (in_cartridge) {
        start_dma(image, load.address + offset, size);
        return true;
    }
    if (fseek(file, offset, SEEK_SET) != 0) {
        return false;
    }
    void *transfer = get_transfer_memory(offset, size);
    if (!transfer) {
        return native_image_read_pixels(file, image, 0, size);
    }
    if (fread(transfer, 1, size, file) != size) {
        return false;
    }
    start_dma(image, (uintptr_t)transfer, size);
    return true;
}

/** Read a cover at half its size, a few rows at a time. */
static bool read_small_pixels (surface_t *image, int width, uint32_t offset, size_t size, bool in_cartridge) {
    static uint16_t rows[ROWS_PER_STEP * COVER_PACK_WIDTH] __attribute__((aligned(16)));
    void *transfer = in_cartridge ? NULL : get_transfer_memory(offset, size);
    if (!in_cartridge && (fseek(file, offset, SEEK_SET) != 0 || (transfer && fread(transfer, 1, size, file) != size))) {
        return false;
    }
    uintptr_t address = in_cartridge ? load.address + offset : (uintptr_t)transfer;
    int stride = width * sizeof(uint16_t);
    for (int y = 0; y < 2 * image->height; y += ROWS_PER_STEP) {
        int count = MIN(ROWS_PER_STEP, 2 * image->height - y);
        if (address) {
            dma_wait();
            data_cache_hit_writeback_invalidate(rows, sizeof(rows));
            dma_read_raw_async(rows, address + y * stride, count * stride);
            dma_wait();
        } else if (fread(rows, stride, count, file) != (size_t)count) {
            return false;
        }
        for (int row = 0; row < count; row += 2) {
            const uint16_t *upper = rows + row * width, *lower = upper + width;
            uint16_t *out = (uint16_t *)((uint8_t *)image->buffer + (y + row) / 2 * image->stride);
            for (int x = 0; x < image->width; x++) {
                out[x] = cover_pack_mix(upper[2 * x], upper[2 * x + 1], lower[2 * x], lower[2 * x + 1]);
            }
        }
    }
    return true;
}

/** Whether the file can be read now. */
static bool prepare_file (void) {
    bool ready = !is_too_early(errors, failed_at) && open_pack();
    waiting = !ready && errors > 0 && errors <= MAX_ERRORS;
    return ready;
}

static surface_t *load_image (const char *rom_path, bool is_small) {
    waiting = false;
    missing = false;
    gave_up = false;
    if (!pack_path[0] || (!covers && !prepare_file())) {
        missing = !pack_path[0];
        return NULL;
    }
    uint64_t key = path_make_key(rom_path);
    const cover_t *cover = bsearch(&key, covers, cover_count, sizeof(*covers), compare_keys);
    if (!cover || cover->width == 0 || cover->height == 0 || cover->width > COVER_PACK_WIDTH || cover->height > COVER_PACK_HEIGHT) {
        missing = true;
        return NULL;
    }
    // Whole sectors, as they are in the file. Reading a part of the last one takes a second command.
    int stride = cover->width * sizeof(uint16_t);
    int size = ALIGN(cover->height * stride, FS_SECTOR_SIZE);
    bool in_cartridge = cover->offset % FS_SECTOR_SIZE == 0 && background_load_has(&load, cover->offset, size);
    if (!in_cartridge && !prepare_file()) {
        return NULL;
    }

    surface_t *image = memory_left() >= (size_t)(is_small ? size / 4 : size) + KEEP_FREE ? malloc(sizeof(*image)) : NULL;
    if (!image) {
        return NULL;
    }
    *image = is_small ? surface_alloc(FMT_RGBA16, cover->width / 2, cover->height / 2) : surface_alloc(FMT_RGBA16, cover->width, (size + stride - 1) / stride);
    image->height = is_small ? image->height : cover->height;
    if (!image->buffer) {
        free(image);
        return NULL;
    }
    if (is_small ? !read_small_pixels(image, cover->width, cover->offset, size, in_cartridge) : !read_pixels(image, cover->offset, size, in_cartridge)) {
        if (!note_failure() || errors > MAX_ERRORS) {
            gave_up = errors > MAX_ERRORS;
            errors = 0;     // Go on with the next cover
            missing = true;
        }
        waiting = errors > 0;
        surface_free(image);
        free(image);
        return NULL;
    }
    errors = in_cartridge ? errors : 0;
    last_loaded = is_small ? last_loaded : image;
    return image;
}

surface_t *cover_pack_load (const char *rom_path) {
    return load_image(rom_path, false);
}

surface_t *cover_pack_load_small (const char *rom_path) {
    return load_image(rom_path, true);
}

void cover_pack_wait (const surface_t *cover) {
    if (cover && cover == last_loaded) {
        dma_wait();
        last_loaded = NULL;
    }
}

void cover_pack_free_index (void) {
    free(covers);
    covers = NULL;
    cover_count = 0;
    if (file) {
        fclose(file);
        file = NULL;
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
    errors = 0;
    load_errors = 0;
    waiting = false;
    opened = false;
    pack_path[0] = '\0';
}
