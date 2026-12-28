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
    char path[64];
    async_file_t file;
    snprintf(path, sizeof(path), "%s%s", storage_prefix, kind == BOX_SCANS_BOX ? "menu/boxes-large.pack" : "menu/labels-large.pack");
    if (!async_file_open_path(&file, path)) {
        return false;
    }
    uint32_t offset = find_game(&file, path_make_key(directory));
    async_file_close(&file);
    return offset > 0 && manual_file_open_inside(path, offset);
}
