// Puts a save on a pak in memory and copies it from there, header and pages.
#pragma once
#include <stdlib.h>
#include <string.h>
#include "menu/pak_image.h"

static inline bool put_note (uint8_t *pak, const uint8_t *note, size_t size) {
    uint16_t pages[PAK_MAX_BANKS * PAK_BANK_PAGES];
    int count = pak_image_add_note(pak, note, size, pages);
    for (int i = 0; i < count; i++) {
        size_t start = PAK_NOTE_HEADER_SIZE + (i * PAK_PAGE_SIZE);
        size_t length = size - start < PAK_PAGE_SIZE ? size - start : PAK_PAGE_SIZE;
        memset(pak + (pages[i] * PAK_PAGE_SIZE), 0, PAK_PAGE_SIZE);
        memcpy(pak + (pages[i] * PAK_PAGE_SIZE), note + start, length);
    }
    return count > 0;
}

static inline uint8_t *extract_note (const uint8_t *pak, int index, size_t *size) {
    uint16_t pages[PAK_MAX_BANKS * PAK_BANK_PAGES];
    uint8_t *note;
    pak_image_start_note(pak, index, &note, size, pages);
    for (size_t i = 0; note && i < (*size - PAK_NOTE_HEADER_SIZE) / PAK_PAGE_SIZE; i++) {
        memcpy(note + PAK_NOTE_HEADER_SIZE + (i * PAK_PAGE_SIZE), pak + (pages[i] * PAK_PAGE_SIZE), PAK_PAGE_SIZE);
    }
    return note;
}
