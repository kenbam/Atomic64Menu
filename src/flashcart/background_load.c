/**
 * @file background_load.c
 * @brief Loads a part of a file into cartridge memory while the menu goes on
 * @ingroup flashcart
 */

#include <string.h>

#include <libdragon.h>

#include "background_load.h"
#include "cart_memory.h"
#include "file_seek.h"
#include "flashcart_utils.h"
#include "utils/fs.h"
#include "utils/utils.h"

#define STEP_SIZE   (128 * 1024)    // One command. Everything else that needs the card waits for it.

static background_load_t *loads = NULL;     // All that were ever opened

bool background_load_open (background_load_t *load, const char *path, uint32_t address, uint32_t start, uint32_t end, bool byte_swap) {
    assert(start % FS_SECTOR_SIZE == 0 && end % FS_SECTOR_SIZE == 0);
    background_load_forget(load);

    background_load_t *known = loads;
    while (known && known != load) {
        known = known->next;
    }
    if (!known) {
        load->next = loads;
        loads = load;
    }

    if (!cart_memory_may_write(address + start, end - start) || !background_read_is_available() || strncmp(path, "sd:/", 4) != 0
        || f_open(&load->fil, strip_fs_prefix((char *)path), FA_READ) != FR_OK) {
        return false;
    }
    fatfs_fix_file_size(&load->fil);
    load->address = address;
    load->byte_swap = byte_swap;
    load->start = load->done = start;
    load->end = MIN(f_size(&load->fil), end);
    load->active = load->start < load->end;
    return load->active;
}

/** Returns false if there are too many pieces. */
static bool add_run (background_load_t *load, LBA_t sector, uint32_t count) {
    sector_run_t *last = load->run_count > 0 ? &load->runs[load->run_count - 1] : NULL;
    if (last && last->sector + last->count == sector) {
        last->count += count;
        return true;
    }
    if (load->run_count == BACKGROUND_LOAD_RUNS) {
        return false;
    }
    load->runs[load->run_count++] = (sector_run_t) { .sector = sector, .count = count };
    return true;
}

void background_load_poll (background_load_t *load) {
    switch (background_read_poll(&load->read)) {
        case BACKGROUND_READ_RUNNING:
            return;
        case BACKGROUND_READ_FAILED:
            background_load_forget(load);
            return;
        case BACKGROUND_READ_DONE:
            load->done += load->read_size;
            load->read_size = 0;
            load->read.state = BACKGROUND_READ_IDLE;
            break;
        case BACKGROUND_READ_IDLE:
            break;
    }

    load->active = load->active && load->done < load->end;
    // After the reset button, the next menu should find the card free.
    if (!load->active || background_read_is_busy() || exception_reset_time() > 0) {
        return;
    }

    if (load->read_size == 0) {
        LBA_t sector;
        UINT size;
        file_seek_t seek = load->done < f_size(&load->fil) ? file_seek(&load->fil, load->done) : FILE_SEEK_DONE;
        if (seek == FILE_SEEK_GOES_ON) {
            return;
        }
        if (seek == FILE_SEEK_FAILED || fatfs_find_sectors(&load->fil, load->done, MIN(load->end - load->done, STEP_SIZE), &sector, &size) != FR_OK) {
            background_load_forget(load);
            return;
        }
        if (!add_run(load, sector, size / FS_SECTOR_SIZE)) {
            load->active = false;
            return;
        }
        load->sector = sector;
        load->read_size = size;
    }
    background_read_start(&load->read, load->sector, load->read_size / FS_SECTOR_SIZE, (void *)(uintptr_t)(load->address + load->done),
        load->byte_swap);
}

bool background_load_has (const background_load_t *load, uint32_t offset, uint32_t size) {
    // Without background reads, the memory belongs to a game.
    return background_read_is_available() && offset >= load->start && offset <= load->done && size <= load->done - offset;
}

bool background_load_is_from (const background_load_t *load, FIL *fil) {
    if (load->done <= load->start || f_size(fil) != f_size(&load->fil)) {
        return false;
    }
    uint32_t offset = load->start;
    for (int i = 0; i < load->run_count && offset < load->done; i++) {
        uint32_t size = MIN(load->runs[i].count * FS_SECTOR_SIZE, load->done - offset);
        LBA_t sector;
        UINT found;
        if (fatfs_find_sectors(fil, offset, size, &sector, &found) != FR_OK || sector != load->runs[i].sector || found != size) {
            return false;
        }
        offset += size;
    }
    return offset == load->done;
}

void background_load_forget (background_load_t *load) {
    background_read_cancel(&load->read);
    load->active = false;
    load->start = load->done = load->end = 0;
    load->read_size = 0;
    load->run_count = 0;
}

void background_load_restart_all (void) {
    for (background_load_t *load = loads; load; load = load->next) {
        background_read_cancel(&load->read);
        load->done = load->start;
        load->read_size = 0;
        load->run_count = 0;
        load->active = load->start < load->end;
    }
}

void background_load_forget_all (void) {
    for (background_load_t *load = loads; load; load = load->next) {
        background_load_forget(load);
    }
}

void background_load_card_written (LBA_t sector, UINT count) {
    for (background_load_t *load = loads; load; load = load->next) {
        for (int i = 0; i < load->run_count; i++) {
            if (load->runs[i].sector < sector + count && sector < load->runs[i].sector + load->runs[i].count) {
                background_load_forget(load);
            }
        }
    }
}
