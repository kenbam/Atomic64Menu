// Random reads and writes through the cache must see exactly what is on the card.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <sanitizer/asan_interface.h>

#include <fatfs/diskio.h>

#define CARD_SECTORS 1003   // The last cache line reaches past the end
#define BAD_SECTOR 500
#define SECTOR 512

static uint8_t card[CARD_SECTORS][SECTOR];
static uint8_t cartridge[(2 * 1024 + 64) * 1024];
static uint8_t other_memory[16 * SECTOR];
static int commands = 0;
static bool fail_writes = false;
static int fail_until_wait = 0;     // Every read fails until the cache has waited this often

#define WITHIN(p, a) ((const uint8_t *)(p) >= (a) && (const uint8_t *)(p) < (a) + sizeof(a))
#define PhysicalAddr(p) (WITHIN(p, cartridge) ? 0x10000000u : WITHIN(p, other_memory) ? 0x12000000u + (uint32_t)((const uint8_t *)(p) - other_memory) : 0u)

// The SC64 writes this one to the card itself. The CPU can't read it, so it is poisoned until then.
#define MOCK_LIBCART_H
#define CART_SC 3
static int cart_type = CART_SC;
static int sc_card_wr_cart (uint32_t address, uint32_t sector, uint32_t count) {
    ASAN_UNPOISON_MEMORY_REGION(other_memory, sizeof(other_memory));
    if (sector + count > CARD_SECTORS) {
        return -1;
    }
    memcpy(card[sector], other_memory + (address - 0x12000000u), (fail_writes ? count / 2 : count) * SECTOR);
    ASAN_POISON_MEMORY_REGION(other_memory, sizeof(other_memory));
    return fail_writes ? -1 : 0;
}

#define FLASHCART_UTILS_H__
#define BACKGROUND_LOAD_H__
#define BACKGROUND_READ_H__
// A DMA only arrives when somebody waits for it. They run in the order they were started.
static struct {
    const void *source;
    void *target;
    size_t length;
} dmas[4];
static int dma_count = 0;

static void dma_wait (void) {
    for (int i = 0; i < dma_count; i++) {
        memcpy(dmas[i].target, dmas[i].source, dmas[i].length);
    }
    dma_count = 0;
}

static void pi_dma_read_data_start (void *src, void *dst, size_t length) {
    if (dma_count == 4) {
        dma_wait();
    }
    memset(dst, 0xDD, length);
    dmas[dma_count].source = src;
    dmas[dma_count].target = dst;
    dmas[dma_count++].length = length;
}

static void pi_dma_read_data (void *src, void *dst, size_t length) {
    pi_dma_read_data_start(src, dst, length);
    dma_wait();
}

// A background read runs until something makes it finish. Then its data goes to RDRAM, next to what the cache copies.
static bool background_runs = false;
static uint8_t background_memory[4096];
static uint8_t background_out[4096];

static void background_step (void) {
    if (background_runs) {
        background_runs = false;
        pi_dma_read_data_start(background_memory, background_out, sizeof(background_out));
    } else {
        background_runs = true;
    }
}

static void background_read_make_way (void) {
    dma_wait();
    background_runs = false;
}

#define FILE_SEEK_H__
static void file_seek_forget_all (void) {}
static void file_seek_card_read (LBA_t sector) {}
static void file_seek_card_written (LBA_t sector, UINT count) {}
static void background_load_forget_all (void) {
}

static void background_load_card_written (LBA_t sector, UINT count) {
}

static void wait_ms (unsigned long ms) {
    if (fail_until_wait > 0) {
        fail_until_wait--;
    }
}

static bool has_expansion = true;
static bool is_memory_expanded (void) {
    return has_expansion;
}

#include "flashcart/sector_cache.c"

DSTATUS __real_disk_initialize (BYTE drive) {
    assert(dma_count == 0 && !background_runs);
    return 0;
}

DRESULT __real_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    assert(dma_count == 0 && !background_runs);
    commands++;
    if (fail_until_wait > 0 || sector + count > CARD_SECTORS || (sector <= BAD_SECTOR && BAD_SECTOR < sector + count)) {
        memset(buffer, 0xEE, SECTOR);
        return RES_ERROR;
    }
    memcpy(buffer, card[sector], count * SECTOR);
    return RES_OK;
}

DRESULT __real_disk_ioctl (BYTE drive, BYTE command, void *buffer) {
    return RES_OK;
}

DRESULT __real_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    assert(dma_count == 0 && !background_runs);
    if (sector + count > CARD_SECTORS) {
        return RES_ERROR;
    }
    // A failed write leaves its first half behind.
    memcpy(card[sector], buffer, (fail_writes ? count / 2 : count) * SECTOR);
    return fail_writes ? RES_ERROR : RES_OK;
}

static int steps = 0;

static void count_step (void) {
    steps++;
}

static bool readable (LBA_t sector, UINT count) {
    return sector + count <= CARD_SECTORS && !(sector <= BAD_SECTOR && BAD_SECTOR < sector + count);
}

static void check_read (LBA_t sector) {
    static uint8_t bytes[SECTOR];
    DRESULT result = __wrap_disk_read(0, bytes, sector, 1);
    assert((result == RES_OK) == readable(sector, 1));
    assert(result != RES_OK || memcmp(bytes, card[sector], SECTOR) == 0);
}

/** A line that is copied ahead, and only used after `others` other lines. The one after it must not take its place. */
static void read_copied_line_late (int others) {
    __wrap_disk_initialize(0);
    sector_cache_use_cart_memory(cartridge);
    check_read(4);
    check_read(8);
    assert(lines[copying_line].first == 12);
    for (int i = 0; i < others; i++) {
        check_read(i < 118 ? 996 - i * LINE_SECTORS : 440 - (i - 118) * LINE_SECTORS);
    }
    for (int i = 0; i < 2; i++) {
        for (LBA_t sector = 8; sector < 24; sector++) {
            check_read(sector);
        }
    }
}

/** With a few lines, each of them is soon the oldest. */
static void test_few_lines (int count) {
    __wrap_disk_initialize(0);
    line_count = count;
    sector_cache_use_cart_memory(cartridge);
    for (int i = 0; i < 20000; i++) {
        LBA_t sector = rand() % 200;
        for (int j = rand() % 12; j > 0; j--, sector += 1 + rand() % LINE_SECTORS) {
            check_read(sector);
        }
        for (int j = rand() % (count + 4); j > 0; j--) {
            check_read(600 + rand() % 400);
        }
        if (rand() % 3 == 0) {
            check_read(sector);     // Go on in order
        }
        if (rand() % 4 == 0) {
            background_step();
        }
    }
    line_count = LINE_COUNT;
}

int main (void) {
    static uint8_t buffer[200 * SECTOR] __attribute__((aligned(16)));
    srand(1);
    __wrap_disk_initialize(0);
    assert(line_count == LINE_COUNT);
    for (size_t i = 0; i < sizeof(card); i++) {
        ((uint8_t *)card)[i] = rand();
    }

    for (int i = 0; i < 300000; i++) {
        if (i == 150000) {
            // From here on, lines come when the second level goes, and the other way around.
            has_expansion = false;
            remove_lines();
        }
        if (rand() % 3 == 0) {
            background_step();
        }
        // Mostly a few hot areas, like directories and the FAT.
        LBA_t sector = (rand() % 4) ? (LBA_t)((rand() % 6) * 170 + rand() % 24) : (LBA_t)(rand() % (CARD_SECTORS + 4));
        UINT count = 1 + rand() % ((rand() % 4) ? 3 : 20);

        if (rand() % 5 == 0) {
            for (size_t j = 0; j < count * SECTOR; j += 61) {
                buffer[j] = rand();
            }
            fail_writes = rand() % 10 == 0;
            if (count <= 16 && rand() % 4 == 0) {
                memcpy(other_memory, buffer, count * SECTOR);
                ASAN_POISON_MEMORY_REGION(other_memory, sizeof(other_memory));
                __wrap_disk_write(0, other_memory, sector, count);
                ASAN_UNPOISON_MEMORY_REGION(other_memory, sizeof(other_memory));
            } else {
                __wrap_disk_write(0, buffer, sector, count);
            }
            continue;
        }

        if (rand() % 1000 == 0) {
            // A game may have been loaded there in the meantime.
            sector_cache_use_cart_memory(NULL);
            memset(cartridge, 0xAA, sizeof(cartridge));
            sector_cache_use_cart_memory((rand() % 4) ? cartridge : NULL);
        }
        if (rand() % 20 == 0) {
            count = 1 + rand() % 200;
        }
        if (rand() % 4 == 0 && stream_next < CARD_SECTORS) {
            sector = stream_next;
            count = 8 + rand() % 28;
        }
        if (rand() % 50 == 0) {
            // In order, like a directory
            for (UINT j = 0; j < count + 30; j++) {
                if (rand() % 4 == 0) {
                    background_step();
                }
                if (rand() % 8 == 0 && sector + j + 5 < CARD_SECTORS) {
                    // Into the line that is just being copied
                    memset(buffer, rand(), SECTOR);
                    fail_writes = rand() % 4 == 0;
                    __wrap_disk_write(0, buffer, sector + j + rand() % 5, 1);
                }
                DRESULT result = __wrap_disk_read(0, buffer, sector + j, 1);
                assert((result == RES_OK) == readable(sector + j, 1));
                assert(result != RES_OK || memcmp(buffer, card[sector + j], SECTOR) == 0);
            }
        }
        uint8_t *target = (count <= 16 && rand() % 10 == 0) ? other_memory : buffer + (count < 200 && rand() % 2 ? 8 : 0);
        DRESULT result = __wrap_disk_read(0, target, sector, count);
        assert((result == RES_OK) == readable(sector, count));
        assert(result != RES_OK || memcmp(target, card[sector], count * SECTOR) == 0);
    }

    has_expansion = true;
    for (int others = 100; others < 132; others++) {
        read_copied_line_late(others);
    }
    for (int count = 5; count < 12; count++) {
        test_few_lines(count);
    }

    // A card that was swapped must not be served from the old one.
    assert(__wrap_disk_read(0, buffer, 8, 1) == RES_OK);
    memset(card, 0x55, sizeof(card));
    __wrap_disk_initialize(0);
    assert(__wrap_disk_read(0, buffer, 8, 1) == RES_OK && buffer[0] == 0x55);

    // Reading a line sector by sector takes a single command.
    sector_cache_use_cart_memory(NULL);
    commands = 0;
    for (LBA_t sector = 160; sector < 176; sector++) {
        assert(__wrap_disk_read(0, buffer, sector, 1) == RES_OK);
    }
    assert(commands == 1);

    // A directory larger than the first level is read once, in blocks of 64 sectors.
    sector_cache_use_cart_memory(cartridge);
    __wrap_disk_initialize(0);
    commands = 0;
    for (int i = 0; i < 3; i++) {
        for (LBA_t sector = 0; sector < 320; sector++) {
            assert(__wrap_disk_read(0, buffer, sector, 1) == RES_OK && memcmp(buffer, card[sector], SECTOR) == 0);
        }
    }
    assert(commands == 5);

    commands = 0;
    assert(__wrap_disk_read(0, buffer, 200, 64) == RES_OK);
    assert(commands == 1);

    // A song that is read in pieces of 8 to 32 sectors that overlap takes one command per block, and leaves the directories in place.
    __wrap_disk_initialize(0);
    assert(__wrap_disk_read(0, buffer, 960, 1) == RES_OK);
    commands = 0;
    for (LBA_t sector = 0; sector < 440; sector += 5) {
        assert(__wrap_disk_read(0, buffer + 1, sector, 11) == RES_OK && memcmp(buffer + 1, card[sector], 11 * SECTOR) == 0);
    }
    assert(commands <= 8);
    int used_blocks = 0;
    for (int i = 0; i < BLOCK_COUNT; i++) {
        used_blocks += blocks[i].valid;
    }
    commands = 0;
    assert(__wrap_disk_read(0, buffer, 964, 1) == RES_OK && commands == 0 && used_blocks <= 9);

    // The search for new games reads in between, and the song keeps what was read ahead.
    __wrap_disk_initialize(0);
    commands = 0;
    int others = 0;
    for (LBA_t sector = 0; sector < 440; sector += 11, others++) {
        assert(__wrap_disk_read(0, buffer, sector, 11) == RES_OK && memcmp(buffer, card[sector], 11 * SECTOR) == 0);
        sector_cache_leave_stream(true);
        assert(__wrap_disk_read(0, buffer, 600 + others * 8, 8) == RES_OK && memcmp(buffer, card[600 + others * 8], 8 * SECTOR) == 0);
        sector_cache_leave_stream(false);
    }
    assert(commands - others <= 8);

    // Reads that fail for a moment are tried again.
    for (int count = 1; count <= 64; count += 63) {
        __wrap_disk_initialize(0);
        fail_until_wait = 2;
        assert(__wrap_disk_read(0, buffer, 200, count) == RES_OK && memcmp(buffer, card[200], count * SECTOR) == 0);
        __wrap_disk_initialize(0);
        fail_until_wait = 3;
        assert(__wrap_disk_read(0, buffer, 200, count) == RES_ERROR);
        fail_until_wait = 0;
    }

    // A bad sector is not a dead card. What the cache still has doesn't hide one.
    assert(!sector_cache_card_is_dead());
    assert(__wrap_disk_read(0, buffer, BAD_SECTOR, 1) == RES_ERROR && !sector_cache_card_is_dead());
    assert(__wrap_disk_read(0, buffer, 0, 1) == RES_OK);
    fail_until_wait = 1000;
    commands = 0;
    assert(!sector_cache_card_is_dead() && commands == 0);
    assert(__wrap_disk_read(0, buffer, 0, 1) == RES_OK);
    assert(__wrap_disk_read(0, buffer, 900, 1) == RES_ERROR && sector_cache_card_is_dead());
    assert(!sector_cache_card_answers());
    fail_until_wait = 0;
    fail_writes = true;
    assert(__wrap_disk_write(0, buffer, 900, 1) == RES_ERROR && !sector_cache_card_is_dead());
    assert(sector_cache_card_answers());
    fail_writes = false;

    // The mixer reads songs, and nothing may be drawn meanwhile.
    sector_cache_on_access(count_step);
    assert(__wrap_disk_read(0, buffer, 8, 1) == RES_OK && __wrap_disk_write(0, buffer, 8, 1) == RES_OK && steps == 2);
    sector_cache_hold_step(true);
    assert(__wrap_disk_read(0, buffer, 8, 1) == RES_OK && __wrap_disk_write(0, buffer, 8, 1) == RES_OK && steps == 2);
    sector_cache_hold_step(false);
    assert(__wrap_disk_read(0, buffer, 8, 1) == RES_OK && steps == 3);
    return 0;
}
