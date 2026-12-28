/**
 * @file box_scans.c
 * @brief The front and the back of boxes and the labels of cartridges as large as they were scanned
 * @ingroup menu
 *
 * The file has a header, the sorted keys of the games, for each one where it starts, and the games. All numbers are big endian.
 */

#include <stdio.h>
#include <stdlib.h>

#include "box_scans.h"
#include "manual_file.h"
#include "path.h"

#define PACK_MAGIC      (0x42584C31)    /**< "BXL1" */
#define MAX_GAMES       (8192)

typedef struct {
    uint32_t magic;
    uint32_t count;
} header_t;

/** The game that box_scans_poll() opens */
static struct {
    async_file_t file;
    char path[64];
    uint32_t offset;    // 0 if there is none
} wanted;

static int compare_keys (const void *a, const void *b) {
    uint64_t key = *(const uint64_t *)a, other = *(const uint64_t *)b;
    return (key > other) - (key < other);
}

/** Returns 0 if the game isn't in the pack. */
static uint32_t find_game (async_file_t *file, uint64_t key) {
    header_t header;
    if (!async_file_read_now(file, 0, &header, sizeof(header)) || header.magic != PACK_MAGIC || header.count == 0 || header.count > MAX_GAMES) {
        return 0;
    }
    uint32_t offset = 0;
    uint32_t size = header.count * sizeof(uint64_t);
    uint64_t *keys = malloc(size);
    if (keys && async_file_read_now(file, sizeof(header), keys, size)) {
        const uint64_t *found = bsearch(&key, keys, header.count, sizeof(*keys), compare_keys);
        if (found && !async_file_read_now(file, sizeof(header) + size + ((found - keys) * sizeof(offset)), &offset, sizeof(offset))) {
            offset = 0;
        }
    }
    free(keys);
    return offset;
}

bool box_scans_open (const char *storage_prefix, box_scans_kind_t kind, const char *directory) {
    box_scans_cancel();
    snprintf(wanted.path, sizeof(wanted.path), "%s%s", storage_prefix, kind == BOX_SCANS_BOX ? "menu/boxes-large.pack" : "menu/labels-large.pack");
    if (!async_file_open_path(&wanted.file, wanted.path)) {
        return false;
    }
    wanted.offset = find_game(&wanted.file, path_make_key(directory));
    if (wanted.offset == 0) {
        async_file_close(&wanted.file);
    }
    return wanted.offset > 0;
}

box_scans_state_t box_scans_poll (void) {
    if (wanted.offset == 0) {
        return BOX_SCANS_FAILED;
    }
    if (!async_file_go_to(&wanted.file, wanted.offset)) {
        return BOX_SCANS_GOES_ON;
    }
    uint32_t offset = wanted.offset;
    box_scans_cancel();
    return manual_file_open_inside(wanted.path, offset) ? BOX_SCANS_OPEN : BOX_SCANS_FAILED;
}

void box_scans_cancel (void) {
    if (wanted.offset > 0) {
        async_file_close(&wanted.file);
        wanted.offset = 0;
    }
}
