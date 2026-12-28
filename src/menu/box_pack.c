/**
 * @file box_pack.c
 * @brief The back, the top and the sides of all boxes in one file
 * @ingroup menu
 *
 * The file has a header, the sorted keys of the games, a table with BOX_PACK_PICTURES entries for each game, and the pixels.
 * All numbers are big endian. Only the keys stay in memory, and the table of the last game.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "menu_paths.h"
#include "box_pack.h"
#include "path.h"

#define PACK_FILE       MENU_DIR "/boxes.pack"
#define PACK_MAGIC      (0x42585032)    /**< "BXP2" */
#define MAX_GAMES       (8192)
#define MAX_SIDE        (320)

typedef struct {
    uint32_t magic;
    uint32_t count;
} header_t;

static char pack_path[64] = "";
static uint64_t *games = NULL;      // The keys, see path_make_key()
static uint32_t game_count = 0;
static bool is_missing = false;     // Or damaged, so don't try again
static uint64_t last_game = 0;
static bool has_last_game = false;
static box_pack_entry_t last_table[BOX_PACK_PICTURES];

const char *box_pack_get_path (void) {
    return pack_path;
}

FILE *box_pack_open (void) {
    FILE *file = fopen(pack_path, "rb");
    if (file) {
        setbuf(file, NULL);
    }
    return file;
}

void box_pack_add_to_checksum (box_pack_checksum_t *checksum, const void *data, size_t size) {
    const uint32_t *word = data;
    uint32_t words = checksum->words, sum = checksum->sum;
    for (const uint32_t *end = word + (size / sizeof(*word)); word < end; word++) {
        words += *word;
        sum += words;
    }
    *checksum = (box_pack_checksum_t) { words, sum };
}

/** Returns true if the keys are there. After a read error, the next call tries again. */
static bool read_games (FILE *file) {
    header_t header;
    if (games) {
        return true;
    }
    if (fread(&header, sizeof(header), 1, file) != 1) {
        is_missing = feof(file);
        return false;
    }
    if (header.magic != PACK_MAGIC || header.count == 0 || header.count > MAX_GAMES) {
        is_missing = true;
        return false;
    }
    uint64_t *keys = malloc(header.count * sizeof(*keys));
    if (!keys) {
        return false;
    }
    if (fread(keys, sizeof(*keys), header.count, file) != header.count) {
        is_missing = feof(file);
        free(keys);
        return false;
    }
    games = keys;
    game_count = header.count;
    return true;
}

static int compare_keys (const void *a, const void *b) {
    uint64_t key = *(const uint64_t *)a, other = *(const uint64_t *)b;
    return (key > other) - (key < other);
}

static file_state_t read_table (FILE *file, uint64_t key) {
    has_last_game = false;
    if (!read_games(file)) {
        return is_missing ? FILE_MISSING : FILE_ERROR;
    }
    memset(last_table, 0, sizeof(last_table));
    const uint64_t *game = bsearch(&key, games, game_count, sizeof(*games), compare_keys);
    if (game) {
        long offset = sizeof(header_t) + (game_count * sizeof(*games)) + ((game - games) * sizeof(last_table));
        if (fseek(file, offset, SEEK_SET) != 0 || fread(last_table, sizeof(last_table), 1, file) != 1) {
            return FILE_ERROR;
        }
    }
    last_game = key;
    has_last_game = true;
    return FILE_FOUND;
}

static file_state_t open_and_read_table (const char *storage_prefix, uint64_t key) {
    snprintf(pack_path, sizeof(pack_path), "%s%s", storage_prefix, PACK_FILE);
    errno = 0;
    FILE *file = box_pack_open();
    if (!file) {
        is_missing = errno == ENOENT;
        return is_missing ? FILE_MISSING : FILE_ERROR;
    }
    file_state_t state = read_table(file, key);
    fclose(file);
    return state;
}

file_state_t box_pack_find (const char *storage_prefix, const char *directory, box_pack_picture_t picture, box_pack_entry_t *entry) {
    if (is_missing) {
        return FILE_MISSING;
    }
    uint64_t key = path_make_key(directory);
    if (!has_last_game || last_game != key) {
        file_state_t state = open_and_read_table(storage_prefix, key);
        if (state != FILE_FOUND) {
            return state;
        }
    }
    *entry = last_table[picture];
    bool is_valid = entry->offset > 0 && entry->offset % FS_SECTOR_SIZE == 0 && entry->width > 0 && entry->height > 0
        && entry->width <= MAX_SIDE && entry->height <= MAX_SIDE;
    return is_valid ? FILE_FOUND : FILE_MISSING;
}
