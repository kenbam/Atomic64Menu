/**
 * @file file_seek.c
 * @brief Goes to a place in a large file without stopping the menu
 * @ingroup flashcart
 */

#include <string.h>

#include <libdragon.h>

#include "file_seek.h"
#include "flashcart_utils.h"
#include "utils/fs.h"
#include "utils/utils.h"

#define STEP_CLUSTERS   (2048)  // 16 sectors of the FAT. That takes 3 ms if the clusters are in a row. Each jump to another part of the FAT takes 0.7 ms.
#define STEP_US         (3000)
#define LOOK_CLUSTERS   (8)     // After so many, look at the time
#define PLACES          (64)
#define FILES           (5)     // The packs of pack_ahead.c, a manual, and one more

typedef struct {
    FATFS *fs;              // NULL if this one is free
    DWORD first_cluster;
    FSIZE_t size;
    BYTE stat;              // On exFAT, whether the clusters are in a row without the FAT
    uint32_t distance;      // In clusters, between two places
    int count;
    DWORD clusters[PLACES];
    uint32_t last_used;
} places_t;

static places_t files[FILES];
static uint32_t seek_clock = 0;
static uint32_t losses = 0;

static places_t *get_places (FIL *fil, uint32_t cluster_count) {
    places_t *oldest = &files[0];
    for (int i = 0; i < FILES; i++) {
        places_t *it = &files[i];
        if (it->fs == fil->obj.fs && it->first_cluster == fil->obj.sclust && it->size == f_size(fil) && it->stat == fil->obj.stat) {
            it->last_used = ++seek_clock;
            return it;
        }
        oldest = it->last_used < oldest->last_used ? it : oldest;
    }
    *oldest = (places_t) {
        .fs = fil->obj.fs,
        .first_cluster = fil->obj.sclust,
        .size = f_size(fil),
        .stat = fil->obj.stat,
        .distance = (cluster_count + PLACES - 1) / PLACES,
        .count = 1,
        .clusters = { fil->obj.sclust },
        .last_used = ++seek_clock,
    };
    return oldest;
}

file_seek_t file_seek (FIL *fil, FSIZE_t offset) {
    FATFS *fs = fil->obj.fs;
    if (!fs || fil->err || offset >= f_size(fil)) {
        return FILE_SEEK_FAILED;
    }
    uint32_t cluster_size = fs->csize * FS_SECTOR_SIZE;
    uint32_t cluster_count = ((f_size(fil) - 1) / cluster_size) + 1;
    // On a boundary, FatFs is still in the cluster before it, and would start again from the first one if it is not.
    uint32_t target = offset > 0 ? (offset - 1) / cluster_size : 0;
    if (cluster_count <= STEP_CLUSTERS) {
        return FILE_SEEK_DONE;
    }

    places_t *places = get_places(fil, cluster_count);
    uint32_t place = MIN(target / places->distance, (uint32_t)places->count - 1);
    uint32_t current = f_tell(fil) > 0 ? (f_tell(fil) - 1) / cluster_size : 0;
    if (f_tell(fil) == 0 || current > target || current < place * places->distance) {
        current = place * places->distance;
        fil->clust = places->clusters[place];
        fil->fptr = ((FSIZE_t)current * cluster_size) + FS_SECTOR_SIZE;
    }

    uint32_t goal = MIN(target, current + STEP_CLUSTERS);
    uint32_t start = TICKS_READ();
    while (current < goal && TICKS_SINCE(start) < TICKS_FROM_US(STEP_US)) {
        uint32_t next = places->count < PLACES ? places->count * places->distance : UINT32_MAX;
        uint32_t stop = MIN(goal, current + LOOK_CLUSTERS);
        current = next > current && next < stop ? next : stop;
        // The end of the first sector: FatFs is in the right cluster and doesn't read the sector.
        if (f_lseek(fil, ((FSIZE_t)current * cluster_size) + FS_SECTOR_SIZE) != FR_OK || fil->clust < 2 || fil->clust >= fs->n_fatent) {
            return FILE_SEEK_FAILED;
        }
        if (current == next) {
            places->clusters[places->count++] = fil->clust;
        }
    }
    return current == target ? FILE_SEEK_DONE : FILE_SEEK_GOES_ON;
}

bool file_read_at (FIL *fil, FSIZE_t offset, void *out, UINT size) {
    file_seek_t state;
    do {
        state = file_seek(fil, offset);
    } while (state == FILE_SEEK_GOES_ON);
    UINT done;
    return state == FILE_SEEK_DONE && f_lseek(fil, offset) == FR_OK && f_read(fil, out, size, &done) == FR_OK && done == size;
}

void file_seek_card_written (LBA_t sector, UINT count) {
    for (int i = 0; i < FILES; i++) {
        FATFS *fs = files[i].fs;
        if (fs && sector < fs->fatbase + ((LBA_t)fs->fsize * fs->n_fats) && fs->fatbase < sector + count) {
            files[i] = (places_t) { 0 };
            losses++;
        }
    }
}

void file_seek_forget_all (void) {
    memset(files, 0, sizeof(files));
    losses++;
}

uint32_t file_seek_get_losses (void) {
    return losses;
}
