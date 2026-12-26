/**
 * @file rom_preload.c
 * @brief Loads a game into cartridge memory while its page is open, so that it starts sooner
 * @ingroup flashcart
 */

#include <stdlib.h>
#include <string.h>

#include "background_load.h"
#include "rom_preload.h"

#define ROM_ADDRESS     (0x10000000)

static background_load_t load;
static char *rom_path = NULL;
static uint32_t memory_end = BACKGROUND_LOAD_MEMORY_END;

void rom_preload_start (const char *path, bool byte_swap) {
    rom_preload_cancel();
    if (!background_read_is_available()) {
        return;
    }
    rom_path = strdup(path);
    if (rom_path) {
        background_load_open(&load, path, ROM_ADDRESS, BACKGROUND_LOAD_MEMORY_START - ROM_ADDRESS, memory_end - ROM_ADDRESS, byte_swap);
    }
}

bool rom_preload_poll (void) {
    if (load.active) {
        background_load_poll(&load);
    }
    return load.active;
}

void rom_preload_cancel (void) {
    background_load_forget(&load);
    free(rom_path);
    rom_path = NULL;
}

uint32_t rom_preload_reserve (uint32_t size) {
    size = (size + 0xFFFF) & ~0xFFFF;
    if (size > memory_end - BACKGROUND_LOAD_MEMORY_START) {
        return 0;
    }
    rom_preload_cancel();
    memory_end -= size;
    return memory_end;
}

void rom_preload_take (const char *path, bool byte_swap, FIL *fil, uint32_t *start, uint32_t *end) {
    *start = *end = 0;
    if (rom_path && strcmp(rom_path, path) == 0 && load.byte_swap == byte_swap && background_load_is_from(&load, fil)) {
        *start = load.start;
        *end = load.done;
    }
    rom_preload_cancel();
}
