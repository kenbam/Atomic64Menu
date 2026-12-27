/**
 * @file card_space.c
 * @brief How much of the SD card is free
 * @ingroup menu
 */

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#include "card_space.h"
#include "menu_paths.h"
#include "utils/fs.h"
#include "utils/utils.h"

#define STEP_SECTORS    (32)
#define RECORD_PATH     "sd:/" MENU_DIR_CACHE "/card_space"
#define RECORD_MAGIC    (0x46524545)            /**< "FREE" */
#define RECORD_DAYS     (7)                     /**< Never pass without a clock */
#define MOVED_SIZE      (64 * 1024 * 1024)      /**< Somebody copied files since the last count */

/** The last count. The number on the card can be wrong by gigabytes, and then it stays wrong by just as much. */
typedef struct {
    uint32_t magic;
    uint32_t clusters;
    uint32_t cluster_sectors;
    uint32_t free_clusters;
    uint32_t card_says;
    int32_t day;
} record_t;

static card_space_t state = CARD_SPACE_COUNTING;
static FATFS *fs;
static WORD mount_id;
static uint32_t *buffer;        // While it counts
static uint32_t next_cluster;
static uint32_t free_clusters;
static uint32_t card_said;      // When the count started
static bool is_low;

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
    fs = NULL;
}

static void end (card_space_t result) {
    card_space_pause();
    state = result;
    is_low = state == CARD_SPACE_KNOWN && to_bytes(free_clusters) < CARD_SPACE_LOW;
}

/** Count the free ones of up to `count` clusters. */
static uint32_t count_free (uint32_t count) {
    uint32_t found = 0;
    if (fs->fs_type == FS_EXFAT) {
        for (uint32_t i = 0; i < count / 32; i++) {
            found += 32 - __builtin_popcount(buffer[i]);
        }
        const uint8_t *bytes = (const uint8_t *)buffer;
        for (uint32_t i = count & ~31; i < count; i++) {
            found += !((bytes[i / 8] >> (i % 8)) & 1);
        }
    } else if (fs->fs_type == FS_FAT32) {
        // The upper 4 bits don't count. The bytes are in the order of a PC.
        static const union { uint8_t bytes[4]; uint32_t word; } mask = { { 0xFF, 0xFF, 0xFF, 0x0F } };
        for (uint32_t i = 0; i < count; i++) {
            found += (buffer[i] & mask.word) == 0;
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

static int32_t get_day (void) {
    return time(NULL) / (24 * 60 * 60);
}

/** Correct the number on the card with the last count. Returns false if it is time for another one. */
static bool use_record (void) {
    char *data;
    size_t size;
    record_t record;
    file_load(RECORD_PATH, sizeof(record), &data, &size);
    bool ok = data && size == sizeof(record);
    if (ok) {
        memcpy(&record, data, sizeof(record));
    }
    free(data);
    if (!ok || record.magic != RECORD_MAGIC || record.clusters != fs->n_fatent || record.cluster_sectors != fs->csize) {
        return false;
    }
    int32_t days = get_day() - record.day;
    int64_t moved = (int64_t)fs->free_clst - record.card_says;
    int64_t now = record.free_clusters + moved;
    if (days < 0 || days >= RECORD_DAYS || to_bytes(llabs(moved)) >= MOVED_SIZE || now < 0 || now > fs->n_fatent - 2) {
        return false;
    }
    free_clusters = now;
    return true;
}

static void save_record (void) {
    record_t record = {
        .magic = RECORD_MAGIC,
        .clusters = fs->n_fatent,
        .cluster_sectors = fs->csize,
        .free_clusters = free_clusters,
        .card_says = card_said,
        .day = get_day(),
    };
    file_save(RECORD_PATH, &record, sizeof(record));    // Without it, the next start counts again
}

static void start (void) {
    fs = fs_get_volume();
    if (!fs || fs->fs_type == FS_FAT12) {
        end(CARD_SPACE_FAILED);
        return;
    }
    mount_id = fs->id;
    card_said = fs->free_clst;
    if (fs->free_clst <= fs->n_fatent - 2 && use_record() && to_bytes(free_clusters) >= CARD_SPACE_LOW) {
        end(CARD_SPACE_KNOWN);
        return;
    }
    free_clusters = 0;
    next_cluster = 0;
}

void card_space_poll (void) {
    if (state != CARD_SPACE_COUNTING) {
        return;
    }
    if (!fs) {
        start();
        return;
    }
    if (!allocate()) {
        return;         // Again next time
    }
    if (fs->fs_type == 0 || fs->id != mount_id) {
        end(CARD_SPACE_FAILED);
        return;
    }

    // The bits of exFAT start at cluster 2. The FAT has two entries in front that are never free.
    bool exfat = fs->fs_type == FS_EXFAT;
    uint32_t in_sector = FS_SECTOR_SIZE * 8 / (exfat ? 1 : fs->fs_type == FS_FAT32 ? 32 : 16);
    uint32_t count = MIN(fs->n_fatent - (exfat ? 2 : 0) - next_cluster, STEP_SECTORS * in_sector);
    LBA_t sector = (exfat ? fs->bitbase : fs->fatbase) + next_cluster / in_sector;
    if (disk_read(fs->pdrv, (BYTE *)buffer, sector, (count + in_sector - 1) / in_sector) != RES_OK) {
        end(CARD_SPACE_FAILED);
        return;
    }
    free_clusters += count_free(count);
    next_cluster += count;
    if (next_cluster == fs->n_fatent - (exfat ? 2 : 0)) {
        // FatFs stops writing when its number gets to 0, even if the card has room.
        // A file written or deleted during the count changes it, so it is only too low if it was before and is now.
        if (MAX(card_said, fs->free_clst) < free_clusters) {
            fs->free_clst = 0xFFFFFFFF;     // Not known
            fs->fsi_flag |= 1;              // The card gets it with the next file that is written
        } else if (card_said <= fs->n_fatent - 2 && fs->free_clst <= fs->n_fatent - 2) {
            save_record();
        }
        end(CARD_SPACE_KNOWN);
    }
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
