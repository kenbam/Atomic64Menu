/**
 * @file disk_pairs.c
 * @brief Remembers which cartridge game an expansion disk was started with
 * @ingroup menu
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "disk_pairs.h"
#include "utils/fs.h"
#include "utils/ini_file.h"

#define PAIRS_MAX   (16)
#define GROUP       "pairs"

typedef struct {
    char *disk;
    char *game;
} pair_t;

static char *pairs_path;
static pair_t pairs[PAIRS_MAX];     // The last one used comes first
static int pair_count;
static bool loaded;
static bool load_failed;            // The file is there but could not be read, so it must not be replaced

static void clear (void) {
    for (int i = 0; i < pair_count; i++) {
        free(pairs[i].disk);
        free(pairs[i].game);
    }
    pair_count = 0;
}

void disk_pairs_init (const char *path) {
    clear();
    free(pairs_path);
    pairs_path = strdup(path);
    loaded = false;
}

static void load (void) {
    if (loaded || !pairs_path) {
        return;
    }
    loaded = true;

    mini_t *ini = ini_load(pairs_path);
    load_failed = !ini && !file_is_missing(pairs_path);
    for (int i = 0; ini && i < PAIRS_MAX; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%d_disk", i);
        const char *disk = mini_get_string(ini, GROUP, key, "");
        snprintf(key, sizeof(key), "%d_game", i);
        const char *game = mini_get_string(ini, GROUP, key, "");
        if (disk[0] == '\0' || game[0] == '\0') {
            continue;
        }
        pairs[pair_count++] = (pair_t) { strdup(disk), strdup(game) };
    }
    mini_free(ini);
}

static void save (void) {
    if (!pairs_path || load_failed) {
        return;
    }
    mini_t *ini = mini_create(pairs_path);
    for (int i = 0; i < pair_count; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%d_disk", i);
        mini_set_string(ini, GROUP, key, pairs[i].disk);
        snprintf(key, sizeof(key), "%d_game", i);
        mini_set_string(ini, GROUP, key, pairs[i].game);
    }
    ini_save(ini);
    mini_free(ini);
}

const char *disk_pairs_get_game (const char *disk_path) {
    load();
    for (int i = 0; i < pair_count; i++) {
        if (strcmp(pairs[i].disk, disk_path) == 0) {
            return pairs[i].game;
        }
    }
    return NULL;
}

const char *disk_pairs_get_disk (const char *game_path) {
    load();
    for (int i = 0; i < pair_count; i++) {
        if (strcmp(pairs[i].game, game_path) == 0) {
            return pairs[i].disk;
        }
    }
    return NULL;
}

void disk_pairs_set (const char *disk_path, const char *game_path) {
    load();
    if (pair_count > 0 && strcmp(pairs[0].disk, disk_path) == 0 && strcmp(pairs[0].game, game_path) == 0) {
        return;
    }

    pair_t pair = { strdup(disk_path), strdup(game_path) };
    if (!pair.disk || !pair.game) {
        free(pair.disk);
        free(pair.game);
        return;
    }

    // A disk has one game. If it is not known yet, it takes the last place.
    int old = 0;
    while (old < pair_count && strcmp(pairs[old].disk, disk_path) != 0) {
        old++;
    }
    if (old == pair_count && pair_count < PAIRS_MAX) {
        pair_count++;
    } else {
        old = old < pair_count ? old : PAIRS_MAX - 1;
        free(pairs[old].disk);
        free(pairs[old].game);
    }
    memmove(&pairs[1], &pairs[0], old * sizeof(pair_t));
    pairs[0] = pair;
    save();
}
