/**
 * @file async_file.c
 * @brief Reads parts of an open file into RDRAM while the menu goes on
 * @ingroup flashcart
 */

#include <string.h>

#include <libdragon.h>

#include "async_file.h"
#include "file_seek.h"
#include "flashcart_utils.h"
#include "utils/fs.h"

void async_file_open (async_file_t *async, FILE *file, const char *path) {
    memset(async, 0, sizeof(*async));
    async->file = file;
    async->has_fil = strncmp(path, "sd:/", 4) == 0 && f_open(&async->fil, strip_fs_prefix((char *)path), FA_READ) == FR_OK;
}

static bool read_now (async_file_t *async) {
    // Surfaces are uncached, but the card is read with DMA and memcpy on cached addresses.
    void *cached = CachedAddr(async->out);
    bool ok = async->has_fil ? file_read_at(&async->fil, async->offset, cached, async->size)
        : fseek(async->file, async->offset, SEEK_SET) == 0 && fread(cached, 1, async->size, async->file) == async->size;
    data_cache_hit_writeback_invalidate(cached, async->size);
    return ok;
}

/** Returns the sector, or 0 if the part isn't in one piece on the card. */
static uint32_t find_sector (async_file_t *async) {
    uint32_t skip = async->offset % FS_SECTOR_SIZE;
    LBA_t sector;
    UINT length;
    bool in_one_piece = background_read_is_available() && skip + async->size <= BACKGROUND_READ_COPY_SIZE
        && fatfs_find_sectors(&async->fil, async->offset - skip, skip + async->size, &sector, &length) == FR_OK
        && length == skip + async->size;
    return in_one_piece ? sector : 0;
}

static bool fail (async_file_t *async) {
    async->read.state = BACKGROUND_READ_FAILED;
    async->is_found = false;
    // FatFs would refuse to read from this file for good.
    async->fil.err = 0;
    async->fil.fptr = 0;
    return true;
}

/** Returns false if it has to go on in the next frame. */
static bool try_to_read (async_file_t *async) {
    if (async->has_fil && !async->is_found) {
        if (async->offset + async->size > f_size(&async->fil)) {
            return fail(async);
        }
        file_seek_t seek = file_seek(&async->fil, async->offset);
        if (seek == FILE_SEEK_GOES_ON) {
            return false;
        }
        if (seek == FILE_SEEK_FAILED) {
            return fail(async);
        }
        async->sector = find_sector(async);
        async->is_found = true;
    }
    if (async->sector != 0 && background_read_is_available()) {
        return background_read_copy(&async->read, async->sector, async->offset % FS_SECTOR_SIZE, async->size, async->out);
    }
    if (!read_now(async)) {
        return fail(async);
    }
    async->read.state = BACKGROUND_READ_DONE;
    return true;
}

bool async_file_read (async_file_t *async, uint32_t offset, void *out, uint32_t size) {
    background_read_cancel(&async->read);
    if (async->offset != offset || async->size != size) {
        async->is_found = false;
        async->sector = 0;
        async->offset = offset;
        async->size = size;
    }
    async->out = out;
    return try_to_read(async);
}

background_read_state_t async_file_poll (async_file_t *async) {
    background_read_state_t state = background_read_poll(&async->read);
    if (state == BACKGROUND_READ_IDLE && async->size > 0) {
        // It has to wait, or a launch took the memory and failed.
        return try_to_read(async) ? async->read.state : BACKGROUND_READ_RUNNING;
    }
    return state;
}

void async_file_cancel (async_file_t *async) {
    async->size = 0;
    background_read_cancel(&async->read);
}
