/**
 * @file async_file.c
 * @brief Reads parts of an open file into RDRAM while the menu goes on
 * @ingroup flashcart
 */

#include <string.h>

#include <libdragon.h>

#include "async_file.h"
#include "flashcart_utils.h"
#include "utils/fs.h"

void async_file_open (async_file_t *async, FILE *file, const char *path) {
    memset(async, 0, sizeof(*async));
    async->file = file;
    async->in_background = background_read_is_available() && strncmp(path, "sd:/", 4) == 0
        && f_open(&async->fil, strip_fs_prefix((char *)path), FA_READ) == FR_OK;
}

static bool read_now (async_file_t *async, uint32_t offset, void *out, uint32_t size) {
    // Surfaces are uncached, but the card is read with DMA and memcpy on cached addresses.
    void *cached = CachedAddr(out);
    bool ok = fseek(async->file, offset, SEEK_SET) == 0 && fread(cached, 1, size, async->file) == size;
    data_cache_hit_writeback_invalidate(cached, size);
    return ok;
}

bool async_file_read (async_file_t *async, uint32_t offset, void *out, uint32_t size) {
    background_read_cancel(&async->read);
    async->offset = offset;
    async->size = size;
    async->out = out;

    if (async->in_background && background_read_is_available()) {
        uint32_t skip = offset % FS_SECTOR_SIZE;
        LBA_t sector;
        UINT length;
        if (offset + size > f_size(&async->fil)) {
            async->read.state = BACKGROUND_READ_FAILED;
            return true;
        }
        if (skip + size <= BACKGROUND_READ_COPY_SIZE
            && fatfs_find_sectors(&async->fil, offset - skip, skip + size, &sector, &length) == FR_OK && length == skip + size) {
            return background_read_copy(&async->read, sector, skip, size, out);
        }
    }

    async->read.state = read_now(async, offset, out, size) ? BACKGROUND_READ_DONE : BACKGROUND_READ_FAILED;
    return true;
}

background_read_state_t async_file_poll (async_file_t *async) {
    background_read_state_t state = background_read_poll(&async->read);
    if (state == BACKGROUND_READ_IDLE && async->size > 0) {
        // A launch took the memory and failed.
        return async_file_read(async, async->offset, async->out, async->size) ? async->read.state : BACKGROUND_READ_RUNNING;
    }
    return state;
}

void async_file_cancel (async_file_t *async) {
    async->size = 0;
    background_read_cancel(&async->read);
}
