/**
 * @file background_read.c
 * @brief Reads from the SD card that go on while the menu does something else
 * @ingroup flashcart
 */

#include <stddef.h>

#include <libdragon.h>

#include "background_read.h"
#include "sc64/sc64_ll.h"

#define SECTOR_SIZE     (512)

static void *copy_buffer = NULL;
static background_read_t *current = NULL;   // The read that sc64_ll started last, unless it was canceled
static bool others_first = false;           // Something more urgent used the card, or could not

static bool bus_is_busy (void) {
    // libdragon would rather have us wait.
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    return dma_busy();
    #pragma GCC diagnostic pop
}

static void end_current (background_read_state_t state) {
    current->state = state;
    current->copying = false;
    current = NULL;
}

/** Continue the current read. Returns true if another one can start. */
static bool update (void) {
    // The status of the SC64 is on the same bus as the DMA, asking for it would wait.
    if (bus_is_busy()) {
        return false;
    }
    sc64_sd_read_t sd_read = sc64_ll_sd_read_poll();
    if (sd_read == SC64_SD_READ_RUNNING) {
        return false;
    }
    if (!current) {
        return true;
    }
    if (sd_read == SC64_SD_READ_FAILED) {
        end_current(BACKGROUND_READ_FAILED);
        return true;
    }
    if (!current->out || current->copying) {
        end_current(BACKGROUND_READ_DONE);
        return true;
    }
    data_cache_hit_writeback_invalidate(CachedAddr(current->out), current->size);
    dma_read_raw_async(current->out, (uint32_t)(uintptr_t)current->address, current->size);
    current->copying = true;
    return false;
}

static void start (background_read_t *read, uint32_t sector, uint32_t count, void *address, bool byte_swap) {
    current = read;
    read->state = BACKGROUND_READ_RUNNING;
    read->copying = false;
    if (sc64_ll_sd_read_start(address, sector, count, byte_swap) != SC64_OK) {
        end_current(BACKGROUND_READ_FAILED);
    }
}

void background_read_use_cart_memory (void *memory) {
    dma_wait();     // Of the sector cache too
    sc64_ll_sd_read_finish();
    if (current) {
        end_current(BACKGROUND_READ_IDLE);
    }
    copy_buffer = memory;
}

bool background_read_is_available (void) {
    return copy_buffer != NULL;
}

bool background_read_start (background_read_t *read, uint32_t sector, uint32_t count, void *address, bool byte_swap) {
    background_read_cancel(read);
    if (!copy_buffer || !update()) {
        return false;
    }
    if (others_first) {
        others_first = false;
        return false;
    }
    read->out = NULL;
    start(read, sector, count, address, byte_swap);
    return true;
}

bool background_read_copy (background_read_t *read, uint32_t sector, uint32_t skip, uint32_t size, void *out) {
    uint32_t end = skip + size;
    assert(end <= BACKGROUND_READ_COPY_SIZE && skip % 2 == 0 && (uintptr_t)out % 16 == 0);
    background_read_cancel(read);
    if (!copy_buffer || !update()) {
        others_first = true;
        return false;
    }
    read->out = out;
    read->address = (uint8_t *)copy_buffer + skip;
    read->size = size;
    start(read, sector, (end + SECTOR_SIZE - 1) / SECTOR_SIZE, copy_buffer, false);
    return true;
}

background_read_state_t background_read_poll (background_read_t *read) {
    if (read->state == BACKGROUND_READ_RUNNING) {
        update();
    }
    return read->state;
}

void background_read_cancel (background_read_t *read) {
    if (read == current) {
        if (read->copying) {
            dma_wait();
        }
        current = NULL;
    }
    read->state = BACKGROUND_READ_IDLE;
    read->copying = false;
}

void background_read_make_way (void) {
    dma_wait();
    sc64_ll_sd_read_finish();
    others_first = true;
}

bool background_read_is_busy (void) {
    return bus_is_busy() || sc64_ll_sd_read_poll() == SC64_SD_READ_RUNNING;
}
