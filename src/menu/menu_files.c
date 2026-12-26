/**
 * @file menu_files.c
 * @brief Whether the files in the ROM of the menu can still be read
 * @ingroup menu
 */

#include <stdint.h>

#include <libdragon.h>

#include "menu_files.h"

#define TITLE           (0x10000020)
#define TITLE_WORDS     (5)
#define TABLE_FIRST     (0x10001000)
#define TABLE_LAST      (0x10005000)
#define TABLE_MAGIC     (0x544F4330)    // TOC0

/** The checksum in the header of homebrew is always 0. The one in the table is of all files in the ROM. */
static uint32_t table = 0;
static uint32_t checksum;
static uint32_t title[TITLE_WORDS];     // Is replaced before the table

void menu_files_init (void) {
    for (int i = 0; i < TITLE_WORDS; i++) {
        title[i] = io_read(TITLE + (i * 4));
    }
    table = TABLE_FIRST;
    while (table < TABLE_LAST && io_read(table) != TABLE_MAGIC) {
        table += 16;
    }
    checksum = io_read(table + 4);
}

bool menu_files_are_there (void) {
    for (int i = 0; i < TITLE_WORDS; i++) {
        if (io_read(TITLE + (i * 4)) != title[i]) {
            return false;
        }
    }
    return io_read(table + 4) == checksum;
}
