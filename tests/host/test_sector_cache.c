// Random reads and writes through the cache must see exactly what is on the card.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fatfs/diskio.h>

#define CARD_SECTORS 1003   // The last cache line reaches past the end
#define BAD_SECTOR 500
#define SECTOR 512

static uint8_t card[CARD_SECTORS][SECTOR];
static uint8_t cartridge[(2 * 1024 + 64) * 1024];
static uint8_t other_memory[16 * SECTOR];
static int commands = 0;
static bool fail_writes = false;

#define WITHIN(p, a) ((const uint8_t *)(p) >= (a) && (const uint8_t *)(p) < (a) + sizeof(a))
#define PhysicalAddr(p) ((WITHIN(p, cartridge) || WITHIN(p, other_memory)) ? 0x10000000u : 0u)

#define FLASHCART_UTILS_H__
#define BACKGROUND_LOAD_H__
#define BACKGROUND_READ_H__
static void pi_dma_read_data (void *src, void *dst, size_t length) {
    memcpy(dst, src, length);
}

static void background_read_make_way (void) {
}

static void background_load_forget_all (void) {
}

static void background_load_card_written (LBA_t sector, UINT count) {
}

static bool is_memory_expanded (void) {
    return true;
}

#include "flashcart/sector_cache.c"

DSTATUS __real_disk_initialize (BYTE drive) {
    return 0;
}

DRESULT __real_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    commands++;
    if (sector + count > CARD_SECTORS || (sector <= BAD_SECTOR && BAD_SECTOR < sector + count)) {
        memset(buffer, 0xEE, SECTOR);
        return RES_ERROR;
    }
    memcpy(buffer, card[sector], count * SECTOR);
    return RES_OK;
}

DRESULT __real_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    if (sector + count > CARD_SECTORS) {
        return RES_ERROR;
    }
    // A failed write leaves its first half behind.
    memcpy(card[sector], buffer, (fail_writes ? count / 2 : count) * SECTOR);
    return fail_writes ? RES_ERROR : RES_OK;
}

static bool readable (LBA_t sector, UINT count) {
    return sector + count <= CARD_SECTORS && !(sector <= BAD_SECTOR && BAD_SECTOR < sector + count);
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
        // Mostly a few hot areas, like directories and the FAT.
        LBA_t sector = (rand() % 4) ? (LBA_t)((rand() % 6) * 170 + rand() % 24) : (LBA_t)(rand() % (CARD_SECTORS + 4));
        UINT count = 1 + rand() % ((rand() % 4) ? 3 : 20);

        if (rand() % 5 == 0) {
            for (size_t j = 0; j < count * SECTOR; j += 61) {
                buffer[j] = rand();
            }
            fail_writes = rand() % 10 == 0;
            __wrap_disk_write(0, buffer, sector, count);
            continue;
        }

        if (rand() % 1000 == 0) {
            // A game may have been loaded there in the meantime.
            memset(cartridge, 0xAA, sizeof(cartridge));
            sector_cache_use_cart_memory((rand() % 4) ? cartridge : NULL);
        }
        if (rand() % 20 == 0) {
            count = 1 + rand() % 200;
        }
        uint8_t *target = (count <= 16 && rand() % 10 == 0) ? other_memory : buffer;
        DRESULT result = __wrap_disk_read(0, target, sector, count);
        assert((result == RES_OK) == readable(sector, count));
        assert(result != RES_OK || memcmp(target, card[sector], count * SECTOR) == 0);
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
    return 0;
}
