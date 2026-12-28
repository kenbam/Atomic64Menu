/**
 * @file sector_cache.c
 * @brief Cache between FatFs and the SD card
 * @ingroup flashcart
 *
 * FatFs keeps a single sector in memory, so finding a file reads every directory of its path
 * and the FAT from the card again. A command costs far more than the sectors it transfers,
 * so small reads fetch more than they need. Writes go to the card right away.
 *
 * The linker puts these functions in front of the ones in libdragon, see --wrap in the Makefile.
 */

#include <malloc.h>
#include <string.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>
#include <libcart/cart.h>

#include "background_load.h"
#include "background_read.h"
#include "file_seek.h"
#include "flashcart_utils.h"
#include "sector_cache.h"

// Copying from the cartridge takes 0.4 ms for a line, and a small directory needs only one.
#define LINE_SECTORS    (4)
#define COMMAND_SECTORS (16)    // As many as libcart reads into RDRAM with one command
// Finding a file reads its whole directory in order. If that is larger than the cache, nothing in here ever helps.
// 256 KB is enough for about 1300 files with long names.
#define LINE_COUNT      (128)
#define LINE_COUNT_4MB  (32)    // Without an Expansion Pak, the second level below catches the rest.
#define LINE_COUNT_START (64)   // The same while a game starts, when that level is off
#define START_KEEP_FREE (64 * 1024)     // For the buffers of a mod
#define DIRECT_SECTORS  (8)     // Reads of this size and up skip the cache
#define STREAM_SECTORS  (32)    // Reads up to this size can be a song
#define READ_ONLY_MARK  (0x103FFFF0)
#define SC64_ERROR      (0x1FFF0004)    // Of the last command, see error_type_t in its firmware
#define READ_ATTEMPTS   (3)
#define RETRY_DELAY_MS  (10)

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
static uint8_t command_data[COMMAND_SECTORS * FF_MAX_SS] __attribute__((aligned(16)));
static uint8_t *more_line_data[LINE_COUNT - LINE_COUNT_4MB];    // For the lines after that. Single ones, to fit between the rest.
static int line_count = LINE_COUNT_4MB;
static uint32_t use_clock = 0;
static BYTE *cart_memory = NULL;
static uint32_t failures = 0;
static bool access_failed = false;  // Since the last sector_cache_card_is_dead()
static BYTE failed_drive = 0;
static int recent_line = 0;
static LBA_t stream_first = 0;      // The last medium read
static LBA_t stream_next = 0;
static bool leaves_stream = false;
static int stream_block = -1;       // The block it was in
static int copying_line = -1;       // The DMA into it may still run
static LBA_t expected_line = 0;     // Comes next if a file or directory is read in order
#ifdef FEATURE_PERF_TRACE
static bool read_only = false;
#endif

DSTATUS __real_disk_initialize (BYTE drive);
static void (*on_access) (void) = NULL;
static bool step_held = false;

DRESULT __real_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count);
DRESULT __real_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count);
DRESULT __real_disk_ioctl (BYTE drive, BYTE command, void *buffer);

// Empty sectors in a row that are not on the card yet, see sector_cache_make_directory()
static struct {
    bool collecting;
    bool failed;
    BYTE drive;
    LBA_t first;
    UINT count;
} empty;

static DRESULT write_collected (void);

#ifdef FEATURE_PERF_TRACE
sector_cache_times_t sector_cache_times;
#endif

/** Read from the card. libcart changes the bus timing, which would break a DMA, and the SC64 runs one command at a time. */
static DRESULT card_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
#ifdef FEATURE_PERF_TRACE
    uint32_t start = TICKS_READ();
#endif
    background_read_make_way();
    DRESULT result = __real_disk_read(drive, buffer, sector, count);
#ifdef FEATURE_PERF_TRACE
    if (result != RES_OK) {
        debugf("CARD read of %u at %lu to %p failed: %08lx\n", count, (uint32_t)sector, buffer, io_read(SC64_ERROR));
    }
    uint32_t us = TICKS_TO_US(TICKS_SINCE(start));
    sector_cache_times.commands++;
    sector_cache_times.us += us;
    sector_cache_times.longest_us = us > sector_cache_times.longest_us ? us : sector_cache_times.longest_us;
#endif
    return result;
}

static uint8_t *line_buffer (int index) {
    return (index < LINE_COUNT_4MB) ? line_data[index] : more_line_data[index - LINE_COUNT_4MB];
}

/** As many as there is memory for, with this much left in one piece. */
static void add_lines (int count, size_t keep_free) {
    while (line_count < count) {
        uint8_t *data = memalign(16, LINE_SECTORS * FF_MAX_SS);
        void *volatile rest = malloc(keep_free);    // volatile, or the compiler removes it
        free(rest);
        if (!data || !rest) {
            free(data);
            return;
        }
        more_line_data[line_count++ - LINE_COUNT_4MB] = data;
    }
}

static void remove_lines (void) {
    recent_line = 0;
    while (line_count > LINE_COUNT_4MB) {
        line_count--;
        lines[line_count] = (line_t) { 0 };
        free(more_line_data[line_count - LINE_COUNT_4MB]);
    }
}

DSTATUS __wrap_disk_initialize (BYTE drive) {
#ifdef FEATURE_PERF_TRACE
    // A game that is loaded later overwrites the mark.
    read_only |= io_read(READ_ONLY_MARK) == 0x52454144 && io_read(READ_ONLY_MARK + 4) == 0x4F4E4C59;    // READONLY
#endif
    if (is_memory_expanded()) {
        add_lines(LINE_COUNT, START_KEEP_FREE);
    }
    background_read_make_way();
    copying_line = -1;
    memset(lines, 0, sizeof(lines));
    memset(blocks, 0, sizeof(blocks));
    stream_block = -1;
    background_load_forget_all();
    file_seek_forget_all();
    return __real_disk_initialize(drive);
}

static bool line_is (int index, BYTE drive, LBA_t first) {
    return lines[index].valid && lines[index].first == first && lines[index].drive == drive;
}

static int line_find (BYTE drive, LBA_t first) {
    if (line_is(recent_line, drive, first)) {
        return recent_line;
    }
    for (int i = 0; i < line_count; i++) {
        if (line_is(i, drive, first)) {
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

/** Returns the place of a line in cartridge memory, after reading its block from the card if needed. NULL if that fails. */
static BYTE *block_get (BYTE drive, LBA_t first) {
    if (!cart_memory) {
        return NULL;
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
            return NULL;
        }
        blocks[index] = (line_t){ .valid = true, .drive = drive, .first = block_first };
    }
    blocks[index].last_used = ++use_clock;
    return BLOCK_ADDRESS(index) + ((first - block_first) * FF_MAX_SS);
}

/** Returns the oldest line, marked as holding the sectors that the caller puts there. */
static int line_take (BYTE drive, LBA_t first) {
    int index = line_oldest();
    if (index == copying_line) {
        dma_wait();
        copying_line = -1;
    }
    lines[index] = (line_t){ .valid = true, .drive = drive, .first = first, .last_used = ++use_clock };
    return index;
}

/** Start to copy the line after this one while the caller works on this one. `source` is the place of this one. */
static void copy_next_line (BYTE drive, LBA_t first, BYTE *source) {
    LBA_t next = first + LINE_SECTORS;
    if (next % BLOCK_SECTORS == 0 || line_find(drive, next) >= 0) {
        return;
    }
    copying_line = line_take(drive, next);
    pi_dma_read_data_start(source + (LINE_SECTORS * FF_MAX_SS), line_buffer(copying_line), LINE_SECTORS * FF_MAX_SS);
}

/** Returns the line that starts at `first`, or NULL when it can't be read. */
static uint8_t *line_get (BYTE drive, LBA_t first) {
    int index = line_find(drive, first);
    bool in_order = first == expected_line;
    bool was_copying = index >= 0 && index == copying_line;
    if (was_copying) {
        lines[index].last_used = ++use_clock;   // Or copy_next_line() could take it, if it was copied long ago
        dma_wait();
        copying_line = -1;
    }

    if (index < 0 || was_copying) {
        BYTE *source = block_get(drive, first);
        if (source) {
            if (index < 0) {
                index = line_take(drive, first);
                pi_dma_read_data(source, line_buffer(index), LINE_SECTORS * FF_MAX_SS);
            }
            if (in_order) {
                copy_next_line(drive, first, source);
            }
        } else if (index < 0) {
            LBA_t command_first = first - (first % COMMAND_SECTORS);
            if (card_read(drive, command_data, command_first, COMMAND_SECTORS) != RES_OK) {
                return NULL;
            }
            for (LBA_t i = 0; i < COMMAND_SECTORS; i += LINE_SECTORS) {
                if (line_find(drive, command_first + i) < 0) {
                    int taken = line_take(drive, command_first + i);
                    memcpy(line_buffer(taken), command_data + (i * FF_MAX_SS), LINE_SECTORS * FF_MAX_SS);
                }
            }
            index = line_find(drive, first);
        }
    }

    expected_line = first + LINE_SECTORS;
    recent_line = index;
    lines[index].last_used = ++use_clock;
    return line_buffer(index);
}

void sector_cache_use_cart_memory (void *memory) {
    dma_wait();
    copying_line = -1;
    memset(blocks, 0, sizeof(blocks));
    stream_block = -1;
    cart_memory = memory;
    if (is_memory_expanded()) {
        return;
    }
    if (memory) {
        remove_lines();
    } else {
        add_lines(LINE_COUNT_START, START_KEEP_FREE);
    }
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

void sector_cache_leave_stream (bool leave) {
    leaves_stream = leave;
}

void sector_cache_hold_step (bool hold) {
    step_held = hold;
}

static void call_step (void) {
    if (on_access && !step_held) {
        on_access();
    }
}

/**
 * A song is read a few KB at a time, and with a slow card each of these commands costs a frame. In order, they come from
 * blocks in cartridge memory. Only one block at a time, or a song would push the directories out. Returns false if it can't.
 */
static bool read_stream (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    // Compressed songs read more than they need and go on somewhere in the middle of it.
    bool in_order = sector >= stream_first && sector <= stream_next;
    stream_first = sector;
    stream_next = sector + count;
    if (!in_order || !cart_memory) {
        return false;
    }
    while (count > 0) {
        LBA_t line = sector - (sector % LINE_SECTORS);
        UINT offset = sector - line;
        UINT length = BLOCK_SECTORS - (sector % BLOCK_SECTORS);
        if (length > count) {
            length = count;
        }
        if (offset + length > COMMAND_SECTORS) {
            length = COMMAND_SECTORS - offset;
        }
        BYTE *source = block_get(drive, line);
        if (!source) {
            return false;
        }
        int block = (source - BLOCK_ADDRESS(0)) / (BLOCK_SECTORS * FF_MAX_SS);
        if (stream_block >= 0 && stream_block != block) {
            blocks[stream_block].last_used = 0;     // Taken for the next one
        }
        stream_block = block;
        pi_dma_read_data(source, command_data, (offset + length) * FF_MAX_SS);
        memcpy(buffer, command_data + (offset * FF_MAX_SS), length * FF_MAX_SS);
        buffer += length * FF_MAX_SS;
        sector += length;
        count -= length;
    }
    return true;
}

static DRESULT read_sectors (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    // ROM files are read straight into the memory of the cartridge.
    bool in_rdram = PhysicalAddr(buffer) < 0x00800000;
    if (in_rdram && cart_memory && count > COMMAND_SECTORS && ((uintptr_t)buffer % 8) == 0) {
        return read_through_cart(drive, buffer, sector, count);
    }
    if (in_rdram && count >= DIRECT_SECTORS && count <= STREAM_SECTORS && !leaves_stream && read_stream(drive, buffer, sector, count)) {
        return RES_OK;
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

static void note_result (BYTE drive, DRESULT result) {
    if (result != RES_OK) {
        access_failed = true;
        failures++;
        failed_drive = drive;
    }
}

DRESULT __wrap_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    if (write_collected() != RES_OK) {
        return RES_ERROR;
    }
    file_seek_card_read(sector);
    DRESULT result = read_sectors(drive, buffer, sector, count);
    // Neither the SC64 nor libcart tries again after a CRC error.
    for (int i = 1; result == RES_ERROR && i < READ_ATTEMPTS; i++) {
        wait_ms(RETRY_DELAY_MS);
        result = read_sectors(drive, buffer, sector, count);
    }
    note_result(drive, result);
    call_step();
    return result;
}

uint32_t sector_cache_get_failures (void) {
    return failures;
}

bool sector_cache_card_answers (void) {
    for (int i = 0; i < READ_ATTEMPTS; i++) {
        if (i > 0) {
            wait_ms(RETRY_DELAY_MS);
        }
        if (card_read(failed_drive, command_data, 0, 1) == RES_OK) {
            return true;
        }
    }
    return false;
}

bool sector_cache_card_is_dead (void) {
    if (!access_failed) {
        return false;
    }
    access_failed = false;
    return !sector_cache_card_answers();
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
    if (PhysicalAddr(buffer) >= 0x00800000) {
        // libdragon only writes from RDRAM. Only suspended games are written from cartridge memory, and only the SC64 has those.
        // cart_card_wr_cart() would also bring this code for the other flashcarts, 2 KB that are never used.
        return cart_type != CART_SC || sc_card_wr_cart(PhysicalAddr(buffer), sector, count) ? RES_ERROR : RES_OK;
    }
    return __real_disk_write(drive, buffer, sector, count);
}

static DRESULT write_through (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    background_read_make_way();
    background_load_card_written(sector, count);
    file_seek_card_written(sector, count);
    DRESULT result = write_sectors(drive, buffer, sector, count);
    note_result(drive, result);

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
        // After an error, some of the sectors may have been written. The CPU can't copy from the cartridge.
        if (result != RES_OK || PhysicalAddr(buffer) >= 0x00800000) {
            line->valid = false;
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
    call_step();
    return result;
}

static bool is_empty (const BYTE *buffer) {
    for (int i = 0; i < FF_MAX_SS; i++) {
        if (buffer[i] != 0) {
            return false;
        }
    }
    return true;
}

static DRESULT write_collected (void) {
    if (empty.count == 0) {
        return RES_OK;
    }
    UINT left = empty.count;
    empty.count = 0;
    memset(command_data, 0, sizeof(command_data));
    while (left > 0) {
        UINT length = left < COMMAND_SECTORS ? left : COMMAND_SECTORS;
        if (write_through(empty.drive, command_data, empty.first, length) != RES_OK) {
            empty.failed = true;
            return RES_ERROR;
        }
        empty.first += length;
        left -= length;
    }
    return RES_OK;
}

DRESULT __wrap_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    bool collect = empty.collecting && count == 1 && is_empty(buffer);
    if (collect && empty.count > 0 && drive == empty.drive && sector == empty.first + empty.count) {
        empty.count++;
        return RES_OK;
    }
    if (write_collected() != RES_OK) {
        return RES_ERROR;
    }
    if (collect) {
        empty.drive = drive;
        empty.first = sector;
        empty.count = 1;
        return RES_OK;
    }
    return write_through(drive, buffer, sector, count);
}

DRESULT __wrap_disk_ioctl (BYTE drive, BYTE command, void *buffer) {
    if (command == CTRL_SYNC && write_collected() != RES_OK) {
        return RES_ERROR;
    }
    return __real_disk_ioctl(drive, command, buffer);
}

bool sector_cache_make_directory (const char *path) {
    empty.failed = false;
    empty.collecting = true;
    FRESULT result = f_mkdir(path);
    empty.collecting = false;
    write_collected();
    return !empty.failed && (result == FR_OK || result == FR_EXIST);
}
