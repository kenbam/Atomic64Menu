/**
 * @file cart_fill.c
 * @brief Overwrite a part of the cartridge memory with one value
 * @ingroup menu
 */

#include <malloc.h>
#include <string.h>

#include "cart_fill.h"
#include "flashcart/flashcart_utils.h"

#define ROM_BASE    (0x10000000)
#define PAGE_SIZE   (16 * 1024)     // The memory is written in pages, as rom_mod.c does

bool cart_fill (uint32_t start, uint32_t end, uint8_t value) {
    if (start >= end) {
        return true;
    }
    uint8_t *page = memalign(16, PAGE_SIZE);
    if (!page) {
        return false;
    }
    for (uint32_t at = start - (start % PAGE_SIZE); at < end; at += PAGE_SIZE) {
        if (at < start || at + PAGE_SIZE > end) {
            // Only a part of it is ours
            pi_dma_read_data((void *)(uintptr_t)(ROM_BASE + at), page, PAGE_SIZE);
            uint32_t from = at < start ? start - at : 0, to = at + PAGE_SIZE > end ? end - at : PAGE_SIZE;
            memset(page + from, value, to - from);
        } else {
            memset(page, value, PAGE_SIZE);
        }
        pi_dma_write_data(page, (void *)(uintptr_t)(ROM_BASE + at), PAGE_SIZE);
    }
    free(page);
    return true;
}

bool cart_write (uint32_t offset, const void *data, uint32_t length) {
    uint32_t start = offset - (offset % PAGE_SIZE);
    if (offset + length > start + PAGE_SIZE) {
        return false;
    }
    uint8_t *page = memalign(16, PAGE_SIZE);
    if (!page) {
        return false;
    }
    pi_dma_read_data((void *)(uintptr_t)(ROM_BASE + start), page, PAGE_SIZE);
    memcpy(page + (offset - start), data, length);
    pi_dma_write_data(page, (void *)(uintptr_t)(ROM_BASE + start), PAGE_SIZE);
    free(page);
    return true;
}
