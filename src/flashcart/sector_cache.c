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

#include <malloc.h>
#include <string.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#include "background_load.h"
#include "background_read.h"
#include "flashcart_utils.h"
#include "sector_cache.h"

#define LINE_SECTORS    (16)    // As many as libcart reads into RDRAM with one command
// Finding a file reads its whole directory in order. If that is larger than the cache, nothing in here ever helps.
// 256 KB is enough for about 1300 files with long names.
#define LINE_COUNT      (32)
#define LINE_COUNT_4MB  (16)
#define DIRECT_SECTORS  (8)     // Reads of this size and up skip the cache
#define READ_ONLY_MARK  (0x103FFFF0)

// Second level, in cartridge memory. It takes one command to fill a block of any size there.
#define BLOCK_SECTORS   (64)
#define BLOCK_COUNT     ((SECTOR_CACHE_CART_MEMORY_SIZE - TRANSFER_SIZE) / (BLOCK_SECTORS * FF_MAX_SS))
#define BLOCK_ADDRESS(i) (cart_memory + TRANSFER_SIZE + ((i) * BLOCK_SECTORS * FF_MAX_SS))
#define TRANSFER_SIZE   (64 * 1024)     // At the start, for large reads that skip the cache

typedef struct {
    bool valid;
    BYTE drive;
    LBA_t first;
    uint32_t last_used;
} line_t;

static line_t lines[LINE_COUNT];
static line_t blocks[BLOCK_COUNT];
static uint8_t line_data[LINE_COUNT_4MB][LINE_SECTORS * FF_MAX_SS] __attribute__((aligned(16)));
static uint8_t *more_line_data = NULL;  // For the lines after that, with an Expansion Pak
static int line_count = LINE_COUNT_4MB;
static uint32_t use_clock = 0;
static BYTE *cart_memory = NULL;
#ifdef FEATURE_PERF_TRACE
static bool read_only = false;
#endif

DSTATUS __real_disk_initialize (BYTE drive);
static void (*on_access) (void) = NULL;

DRESULT __real_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count);
DRESULT __real_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count);

/** Read from the card. libcart changes the bus timing, which would break a DMA, and the SC64 runs one command at a time. */
static DRESULT card_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    background_read_make_way();
    return __real_disk_read(drive, buffer, sector, count);
}

static uint8_t *line_buffer (int index) {
    return (index < LINE_COUNT_4MB) ? line_data[index] : more_line_data + ((index - LINE_COUNT_4MB) * LINE_SECTORS * FF_MAX_SS);
}

DSTATUS __wrap_disk_initialize (BYTE drive) {
#ifdef FEATURE_PERF_TRACE
    // A game that is loaded later overwrites the mark.
    read_only |= io_read(READ_ONLY_MARK) == 0x52454144 && io_read(READ_ONLY_MARK + 4) == 0x4F4E4C59;    // READONLY
#endif
    if (!more_line_data && is_memory_expanded()) {
        more_line_data = memalign(16, (LINE_COUNT - LINE_COUNT_4MB) * LINE_SECTORS * FF_MAX_SS);
        line_count = more_line_data ? LINE_COUNT : LINE_COUNT_4MB;
    }
    memset(lines, 0, sizeof(lines));
    memset(blocks, 0, sizeof(blocks));
    background_read_make_way();
    background_load_forget_all();
    return __real_disk_initialize(drive);
}

static int line_find (BYTE drive, LBA_t first) {
    for (int i = 0; i < line_count; i++) {
        if (lines[i].valid && lines[i].first == first && lines[i].drive == drive) {
            return i;
        }
    }
    return -1;
}

static int line_oldest (void) {
    int oldest = 0;
    for (int i = 1; i < line_count; i++) {
        if (lines[i].last_used < lines[oldest].last_used) {
            oldest = i;
        }
    }
    return oldest;
}

/** Read a line from the block in cartridge memory that holds it, after reading that block from the card if needed. */
static bool line_read_block (BYTE drive, uint8_t *data, LBA_t first) {
    if (!cart_memory) {
        return false;
    }

    LBA_t block_first = first - (first % BLOCK_SECTORS);
    int index = -1;
    int oldest = 0;
    for (int i = 0; i < BLOCK_COUNT && index < 0; i++) {
        if (blocks[i].valid && blocks[i].first == block_first && blocks[i].drive == drive) {
            index = i;
        } else if (blocks[i].last_used < blocks[oldest].last_used) {
            oldest = i;
        }
    }

    if (index < 0) {
        index = oldest;
        blocks[index] = (line_t){ 0 };
        if (card_read(drive, BLOCK_ADDRESS(index), block_first, BLOCK_SECTORS) != RES_OK) {
            return false;
        }
        blocks[index] = (line_t){ .valid = true, .drive = drive, .first = block_first };
    }
    blocks[index].last_used = ++use_clock;
    pi_dma_read_data(BLOCK_ADDRESS(index) + ((first - block_first) * FF_MAX_SS), data, LINE_SECTORS * FF_MAX_SS);
    return true;
}

/** Returns the line that starts at `first`, or NULL when it can't be read. */
static uint8_t *line_get (BYTE drive, LBA_t first) {
    int index = line_find(drive, first);
    if (index >= 0) {
        lines[index].last_used = ++use_clock;
        return line_buffer(index);
    }

    index = line_oldest();
    uint8_t *data = line_buffer(index);
    bool valid = line_read_block(drive, data, first) || card_read(drive, data, first, LINE_SECTORS) == RES_OK;
    lines[index] = (line_t){ .valid = valid, .drive = drive, .first = first, .last_used = valid ? ++use_clock : 0 };
    return valid ? data : NULL;
}

void sector_cache_use_cart_memory (void *memory) {
    memset(blocks, 0, sizeof(blocks));
    cart_memory = memory;
}

void *sector_cache_get_transfer_memory (void) {
    return cart_memory;
}

static DRESULT read_through_cart (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    while (count > 0) {
        UINT length = TRANSFER_SIZE / FF_MAX_SS;
        if (length > count) {
            length = count;
        }
        DRESULT result = card_read(drive, cart_memory, sector, length);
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

void sector_cache_on_access (void (*step) (void)) {
    on_access = step;
}

static DRESULT read_sectors (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    // ROM files are read straight into the memory of the cartridge.
    bool in_rdram = PhysicalAddr(buffer) < 0x00800000;
    if (in_rdram && cart_memory && count > LINE_SECTORS && ((uintptr_t)buffer % 8) == 0) {
        return read_through_cart(drive, buffer, sector, count);
    }
    if (!in_rdram || count >= DIRECT_SECTORS) {
        return card_read(drive, buffer, sector, count);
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
            return card_read(drive, buffer, sector, count);
        }
        memcpy(buffer, line + (offset * FF_MAX_SS), length * FF_MAX_SS);

        buffer += length * FF_MAX_SS;
        sector += length;
        count -= length;
    }
    return RES_OK;
}

DRESULT __wrap_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    DRESULT result = read_sectors(drive, buffer, sector, count);
    if (on_access) {
        on_access();
    }
    return result;
}

#ifdef FEATURE_PERF_TRACE
bool sector_cache_is_read_only (void) {
    return read_only;
}
#endif

static DRESULT write_sectors (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
#ifdef FEATURE_PERF_TRACE
    if (sector_cache_is_read_only()) {
        return RES_OK;
    }
#endif
    return __real_disk_write(drive, buffer, sector, count);
}

DRESULT __wrap_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    background_read_make_way();
    background_load_card_written(sector, count);
    DRESULT result = write_sectors(drive, buffer, sector, count);

    for (int i = 0; i < BLOCK_COUNT; i++) {
        if (blocks[i].drive == drive && blocks[i].first < sector + count && sector < blocks[i].first + BLOCK_SECTORS) {
            blocks[i] = (line_t){ 0 };
        }
    }

    for (int i = 0; i < line_count; i++) {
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
            line_buffer(i) + ((start - line->first) * FF_MAX_SS),
            buffer + ((start - sector) * FF_MAX_SS),
            (end - start) * FF_MAX_SS
        );
    }
    if (on_access) {
        on_access();
    }
    return result;
}
