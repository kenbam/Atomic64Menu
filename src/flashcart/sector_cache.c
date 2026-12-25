/**
 * @file sector_cache.c
 * @brief Cache between FatFs and the SD card
 * @ingroup flashcart
 *
 * FatFs keeps a single sector in memory, so finding a file reads every directory of its path
 * and the FAT from the card again. A command costs far more than the sectors it transfers,
 * so small reads fetch a whole line. Writes go to the card right away.
 *
 * The linker puts these functions in front of the ones in libdragon, see --wrap in the Makefile.
 */

#include <string.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#include "flashcart_utils.h"
#include "sector_cache.h"

#define LINE_SECTORS    (16)    // As many as libcart reads into RDRAM with one command
#ifndef LINE_COUNT
#define LINE_COUNT      (16)
#endif
#define AHEAD_LINES     (4)     // Read with one command when a directory or the FAT is read in order
#define DIRECT_SECTORS  (8)     // Reads of this size and up skip the cache

typedef struct {
    bool valid;
    BYTE drive;
    LBA_t first;
    uint32_t last_used;
} line_t;

static line_t lines[LINE_COUNT];
static uint8_t line_data[LINE_COUNT][LINE_SECTORS * FF_MAX_SS] __attribute__((aligned(16)));
static uint32_t use_clock = 0;
static LBA_t next_first = 0;    // Where the last read into the cache ended
static BYTE *cart_memory = NULL;

DSTATUS __real_disk_initialize (BYTE drive);
DRESULT __real_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count);
DRESULT __real_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count);

DSTATUS __wrap_disk_initialize (BYTE drive) {
    memset(lines, 0, sizeof(lines));
    return __real_disk_initialize(drive);
}

static int line_find (BYTE drive, LBA_t first) {
    for (int i = 0; i < LINE_COUNT; i++) {
        if (lines[i].valid && lines[i].first == first && lines[i].drive == drive) {
            return i;
        }
    }
    return -1;
}

static int line_oldest (void) {
    int oldest = 0;
    for (int i = 1; i < LINE_COUNT; i++) {
        if (lines[i].last_used < lines[oldest].last_used) {
            oldest = i;
        }
    }
    return oldest;
}

static void line_set (int index, BYTE drive, LBA_t first, bool valid) {
    lines[index] = (line_t){ .valid = valid, .drive = drive, .first = first, .last_used = valid ? ++use_clock : 0 };
}

/** Returns the line that starts at `first`, or NULL when it can't be read. */
static uint8_t *line_get (BYTE drive, LBA_t first) {
    int index = line_find(drive, first);
    if (index >= 0) {
        lines[index].last_used = ++use_clock;
        return line_data[index];
    }

    if (cart_memory && first == next_first
        && __real_disk_read(drive, cart_memory, first, AHEAD_LINES * LINE_SECTORS) == RES_OK) {
        // The line that was asked for goes last, so it is the newest.
        for (int i = AHEAD_LINES - 1; i >= 0; i--) {
            LBA_t line_first = first + (i * LINE_SECTORS);
            if (line_find(drive, line_first) < 0) {
                index = line_oldest();
                pi_dma_read_data(cart_memory + (i * LINE_SECTORS * FF_MAX_SS), line_data[index], LINE_SECTORS * FF_MAX_SS);
                line_set(index, drive, line_first, true);
            }
        }
        next_first = first + (AHEAD_LINES * LINE_SECTORS);
        return line_data[index];
    }

    index = line_oldest();
    bool valid = __real_disk_read(drive, line_data[index], first, LINE_SECTORS) == RES_OK;
    line_set(index, drive, first, valid);
    next_first = first + LINE_SECTORS;
    return valid ? line_data[index] : NULL;
}

void sector_cache_use_cart_memory (void *memory) {
    cart_memory = memory;
}

static DRESULT read_through_cart (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    while (count > 0) {
        UINT length = SECTOR_CACHE_CART_MEMORY_SIZE / FF_MAX_SS;
        if (length > count) {
            length = count;
        }
        DRESULT result = __real_disk_read(drive, cart_memory, sector, length);
        if (result != RES_OK) {
            return result;
        }
        pi_dma_read_data(cart_memory, buffer, length * FF_MAX_SS);
        buffer += length * FF_MAX_SS;
        sector += length;
        count -= length;
    }
    return RES_OK;
}

DRESULT __wrap_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    // ROM files are read straight into the memory of the cartridge.
    bool in_rdram = PhysicalAddr(buffer) < 0x00800000;
    if (in_rdram && cart_memory && count > LINE_SECTORS && ((uintptr_t)buffer % 8) == 0) {
        return read_through_cart(drive, buffer, sector, count);
    }
    if (!in_rdram || count >= DIRECT_SECTORS) {
        return __real_disk_read(drive, buffer, sector, count);
    }

    while (count > 0) {
        UINT offset = sector % LINE_SECTORS;
        UINT length = LINE_SECTORS - offset;
        if (length > count) {
            length = count;
        }

        const uint8_t *line = line_get(drive, sector - offset);
        if (!line) {
            // The line may reach past the end of the card, or into a bad sector nobody asked for.
            return __real_disk_read(drive, buffer, sector, count);
        }
        memcpy(buffer, line + (offset * FF_MAX_SS), length * FF_MAX_SS);

        buffer += length * FF_MAX_SS;
        sector += length;
        count -= length;
    }
    return RES_OK;
}

DRESULT __wrap_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    DRESULT result = __real_disk_write(drive, buffer, sector, count);

    for (int i = 0; i < LINE_COUNT; i++) {
        line_t *line = &lines[i];
        if (!line->valid || line->drive != drive || line->first >= sector + count || sector >= line->first + LINE_SECTORS) {
            continue;
        }
        if (result != RES_OK) {
            line->valid = false;    // Some of the sectors may have been written
            continue;
        }
        LBA_t start = (sector > line->first) ? sector : line->first;
        LBA_t end = (sector + count < line->first + LINE_SECTORS) ? sector + count : line->first + LINE_SECTORS;
        memcpy(
            line_data[i] + ((start - line->first) * FF_MAX_SS),
            buffer + ((start - sector) * FF_MAX_SS),
            (end - start) * FF_MAX_SS
        );
    }
    return result;
}
