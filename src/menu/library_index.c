/**
 * @file library_index.c
 * @brief What is known about every game on the card, from one file
 * @ingroup menu
 *
 * The file has a header, the games sorted by key, and the texts. All numbers are big endian.
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "library_index.h"
#include "path.h"
#include "utils/hash.h"

#define INDEX_FILE      "menu/library.idx"
#define INDEX_MAGIC     (0x4C494231)    /**< "LIB1" */
#define MAX_GAMES       (8192)
#define MAX_TEXT_SIZE   (1024 * 1024)

typedef struct {
    uint32_t magic;
    uint32_t count;
    uint32_t text_size;
    uint32_t checksum;      /**< Of everything after the header */
} header_t;

_Static_assert(sizeof(library_game_t) == 64, "Same size as in the file");

static library_game_t *games = NULL;    // The texts follow in the same allocation
static const char *texts = NULL;
static int game_count = 0;

static uint32_t get_checksum (const uint32_t *words, size_t count) {
    uint32_t checksum = FNV1A_32_OFFSET_BASIS;
    for (size_t i = 0; i < count; i++) {
        checksum = (checksum ^ words[i]) * FNV1A_32_PRIME;
    }
    return checksum;
}

static bool game_is_valid (const library_game_t *game, const header_t *header) {
    bool valid = game->path < header->text_size && game->title < header->text_size && game->hook < header->text_size
        && game->genres < header->text_size && game->developer < header->text_size && game->best < header->count;
    for (int i = 0; i < LIBRARY_SIMILAR; i++) {
        valid = valid && (game->similar[i] < header->count || game->similar[i] == LIBRARY_NO_GAME);
    }
    return valid;
}

static library_game_t *read_index (FILE *file, header_t *header) {
    if (fread(header, sizeof(*header), 1, file) != 1 || header->magic != INDEX_MAGIC
        || header->count == 0 || header->count > MAX_GAMES
        || header->text_size == 0 || header->text_size > MAX_TEXT_SIZE || header->text_size % sizeof(uint32_t) != 0) {
        return NULL;
    }
    size_t size = header->count * sizeof(library_game_t) + header->text_size;
    library_game_t *data = malloc(size);
    bool valid = data && fread(data, 1, size, file) == size
        && get_checksum((const uint32_t *)data, size / sizeof(uint32_t)) == header->checksum
        && ((const char *)data)[size - 1] == '\0';
    for (uint32_t i = 0; valid && i < header->count; i++) {
        valid = game_is_valid(&data[i], header);
    }
    if (!valid) {
        free(data);
        return NULL;
    }
    return data;
}

void library_index_load (const char *storage_prefix) {
    free(games);
    games = NULL;
    game_count = 0;

    char path[64];
    snprintf(path, sizeof(path), "%s%s", storage_prefix, INDEX_FILE);
    FILE *file = fopen(path, "rb");
    if (!file) {
        return;
    }
    setbuf(file, NULL);
    header_t header;
    games = read_index(file, &header);
    fclose(file);
    if (games) {
        game_count = header.count;
        texts = (const char *)&games[game_count];
    }
}

int library_index_count (void) {
    return game_count;
}

const library_game_t *library_index_get (int game) {
    return &games[game];
}

const char *library_index_text (uint32_t offset) {
    return &texts[offset];
}

void library_index_get_path (int game, const char *storage_prefix, char *path, size_t size) {
    // Random games need the paths of the whole library in one frame, so no snprintf.
    strlcpy(path, storage_prefix, size);
    strlcat(path, library_index_text(games[game].path), size);
}

int library_index_find (const char *path, uint64_t check_code) {
    uint64_t key = path_make_key(path);
    int first = 0;
    int end = game_count;
    while (first < end) {
        int middle = (first + end) / 2;
        if (games[middle].key < key) {
            first = middle + 1;
        } else {
            end = middle;
        }
    }
    if (first < game_count && games[first].key == key) {
        return first;
    }
    for (int i = 0; check_code != 0 && i < game_count; i++) {
        if (games[i].check_code == check_code) {
            return i;
        }
    }
    return -1;
}

static bool has_code (const char *title, const library_game_t *game) {
    char code[sizeof(game->game_code) + 1] = {0};
    memcpy(code, game->game_code, sizeof(game->game_code));
    return code[0] && strstr(title, code);
}

/** A disk like "NUD-EFZE-USA" has only its code for a name. Another copy may have a real one. */
static const char *find_better_title (const library_game_t *disk, const char *title) {
    for (int i = 0; i < game_count; i++) {
        const char *other = library_index_text(games[i].title);
        if (games[i].is_disk && memcmp(games[i].game_code, disk->game_code, sizeof(disk->game_code)) == 0 && !has_code(other, disk)) {
            return other;
        }
    }
    return title;
}

const char *library_index_find_title (const char *path) {
    int game = library_index_find(path, 0);
    if (game < 0) {
        return NULL;
    }
    const char *title = library_index_text(games[game].title);
    return games[game].is_disk && has_code(title, &games[game]) ? find_better_title(&games[game], title) : title;
}
