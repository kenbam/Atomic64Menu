/**
 * @file card_space.c
 * @brief How much of the SD card is free
 * @ingroup menu
 */

#include <stdlib.h>

#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#include "card_space.h"
#include "utils/fs.h"
#include "utils/utils.h"

#define STEP_SECTORS    (32)
#define ROOM_CLUSTERS   (256)       // In a row, enough for what the menu writes

static card_space_t state = CARD_SPACE_COUNTING;
static FATFS *fs;
static WORD mount_id;
static uint32_t *buffer;        // While it counts
static uint32_t next_cluster;
static uint32_t free_clusters;
static bool is_low;
static struct { uint32_t first, count; } run, longest_run;     // Free clusters in a row
static bool looks_for_room;     // The number is known already
static uint32_t room_start, room_end;

static uint64_t to_bytes (uint32_t clusters) {
    return (uint64_t)clusters * fs->csize * FS_SECTOR_SIZE;
}

void card_space_pause (void) {
    free(buffer);
    buffer = NULL;
}

void card_space_start_again (void) {
    card_space_pause();
    state = CARD_SPACE_COUNTING;
    looks_for_room = false;
    fs = NULL;
}

static void end (card_space_t result) {
    card_space_pause();
    state = result;
    is_low = state == CARD_SPACE_KNOWN && to_bytes(free_clusters) < CARD_SPACE_LOW;
}

static void give_up (void) {
    if (!looks_for_room) {
        end(CARD_SPACE_FAILED);
    }
    looks_for_room = false;
    card_space_pause();
}

static void add_to_run (bool is_free, uint32_t first, uint32_t count) {
    if (!is_free) {
        run.count = 0;
        return;
    }
    run.first = run.count ? run.first : first;
    run.count += count;
    longest_run = run.count > longest_run.count ? run : longest_run;
}

/** FatFs looks for room one cluster at a time from here on. */
static void use_room (void) {
    if (longest_run.count > 0) {
        fs->last_clst = longest_run.first;
    }
    looks_for_room = false;
    card_space_pause();
}

/** Count the free ones of up to `count` clusters. */
static uint32_t count_free (uint32_t count) {
    uint32_t found = 0;
    if (fs->fs_type == FS_EXFAT) {
        for (uint32_t i = 0; i < count / 32; i++) {
            found += 32 - __builtin_popcount(buffer[i]);
            add_to_run(buffer[i] == 0, next_cluster + 2 + (i * 32), 32);
        }
        const uint8_t *bytes = (const uint8_t *)buffer;
        for (uint32_t i = count & ~31; i < count; i++) {
            found += !((bytes[i / 8] >> (i % 8)) & 1);
        }
    } else if (fs->fs_type == FS_FAT32) {
        // The upper 4 bits don't count. The bytes are in the order of a PC.
        static const union { uint8_t bytes[4]; uint32_t word; } mask = { { 0xFF, 0xFF, 0xFF, 0x0F } };
        for (uint32_t i = 0; i < count; i++) {
            bool is_free = (buffer[i] & mask.word) == 0;
            found += is_free;
            add_to_run(is_free, next_cluster + i, 1);
        }
    } else {
        const uint16_t *entries = (const uint16_t *)buffer;
        for (uint32_t i = 0; i < count; i++) {
            found += entries[i] == 0;
        }
    }
    return found;
}

static bool allocate (void) {
    if (!buffer) {
        buffer = malloc(STEP_SECTORS * FS_SECTOR_SIZE);
    }
    return buffer != NULL;
}

static void start (void) {
    fs = fs_get_volume();
    if (!fs || fs->fs_type == FS_FAT12) {
        end(CARD_SPACE_FAILED);
        return;
    }
    mount_id = fs->id;
    run.count = longest_run.count = 0;
    if (fs->free_clst <= fs->n_fatent - 2) {
        free_clusters = fs->free_clst;
        if (to_bytes(free_clusters) >= CARD_SPACE_LOW) {
            end(CARD_SPACE_KNOWN);
            looks_for_room = fs->fs_type == FS_FAT32;
            next_cluster = room_start = fs->last_clst < fs->n_fatent ? fs->last_clst / 128 * 128 : 0;     // Whole sectors
            room_end = fs->n_fatent;
            return;
        }
    }
    free_clusters = 0;
    next_cluster = 0;
}

bool card_space_poll (void) {
    if (state != CARD_SPACE_COUNTING && !looks_for_room) {
        return false;
    }
    if (!fs) {
        start();
        return false;
    }
    if (!allocate()) {
        return false;         // Again next time
    }
    if (fs->fs_type == 0 || fs->id != mount_id) {
        give_up();
        return false;
    }

    // The bits of exFAT start at cluster 2. The FAT has two entries in front that are never free.
    bool exfat = fs->fs_type == FS_EXFAT;
    uint32_t in_sector = FS_SECTOR_SIZE * 8 / (exfat ? 1 : fs->fs_type == FS_FAT32 ? 32 : 16);
    uint32_t count = MIN(fs->n_fatent - (exfat ? 2 : 0) - next_cluster, STEP_SECTORS * in_sector);
    LBA_t sector = (exfat ? fs->bitbase : fs->fatbase) + next_cluster / in_sector;
    if (disk_read(fs->pdrv, (BYTE *)buffer, sector, (count + in_sector - 1) / in_sector) != RES_OK) {
        give_up();
        return true;
    }
    uint32_t found = count_free(count);
    next_cluster += count;
    if (looks_for_room) {
        if (longest_run.count >= ROOM_CLUSTERS || (next_cluster >= room_end && room_start == 0)) {
            use_room();
        } else if (next_cluster >= room_end) {
            // The room is at the front, from deleted games.
            room_end = room_start;
            room_start = next_cluster = run.count = 0;
        }
        return true;
    }
    free_clusters += found;
    if (next_cluster == fs->n_fatent - (exfat ? 2 : 0)) {
        // FatFs stops writing when its number gets to 0, even if the card has room.
        // A file written during the count also makes it lower. Then this only costs another count at the next start.
        if (fs->free_clst < free_clusters) {
            fs->free_clst = 0xFFFFFFFF;     // Not known
            fs->fsi_flag |= 1;              // The card gets it with the next file that is written
        }
        use_room();
        end(CARD_SPACE_KNOWN);
    }
    return true;
}

bool card_space_is_looking (void) {
    return state == CARD_SPACE_COUNTING || looks_for_room;
}

card_space_t card_space_get (uint64_t *free_size, uint64_t *total_size) {
    if (state == CARD_SPACE_KNOWN) {
        *free_size = to_bytes(free_clusters);
        *total_size = to_bytes(fs->n_fatent - 2);
    }
    return state;
}

bool card_space_take_low (void) {
    bool low = is_low;
    is_low = false;
    return low;
}
