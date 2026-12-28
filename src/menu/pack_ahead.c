/**
 * @file pack_ahead.c
 * @brief Goes through the packs with boxes and labels while the menu is idle
 * @ingroup menu
 */

#include <stdio.h>

#include "flashcart/async_file.h"
#include "flashcart/file_seek.h"
#include "pack_ahead.h"

#define PACK_COUNT  (3)

static const char *const packs[PACK_COUNT] = { "menu/boxes.pack", "menu/boxes-large.pack", "menu/labels-large.pack" };

static async_file_t file;
static bool is_open = false;
static int next = 0;
static uint32_t known_losses = 0;

void pack_ahead_poll (const char *storage_prefix) {
    if (known_losses != file_seek_get_losses()) {
        known_losses = file_seek_get_losses();
        next = 0;
        if (is_open) {
            async_file_close(&file);
            is_open = false;
        }
    }
    if (next == PACK_COUNT) {
        return;
    }
    if (!is_open) {
        char path[64];
        snprintf(path, sizeof(path), "%s%s", storage_prefix, packs[next]);
        is_open = async_file_open_path(&file, path);
        next += !is_open;
        return;
    }
    int64_t size = async_file_get_size(&file);
    if (size <= 0 || async_file_go_to(&file, size - 1)) {
        async_file_close(&file);
        is_open = false;
        next++;
    }
}
