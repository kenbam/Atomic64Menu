/**
 * @file disk_library.c
 * @brief The 64DD disks on the card, and the cartridge games that work with them
 * @ingroup menu
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <libdragon.h>

#include "card_walk.h"
#include "disk_library.h"
#include "disk_match.h"
#include "game_type.h"
#include "path.h"
#include "rom_info.h"
#include "utils/fs.h"

#define ROM_SIZE_MIN    (4096)      // Smaller files have no complete header
#define SAVES_FOLDER    "saves"     // One in every folder with games

typedef struct {
    char *path;
    int64_t size;
    bool read;                      // The fields below are known
    disk_info_t disk;
    char game_code[4];
    uint8_t version;
} library_file_t;

typedef struct {
    library_file_t *items;
    int count;
    int capacity;
    int next;                       // First one that was not opened yet
} library_list_t;

typedef enum {
    SEARCH_NONE,
    SEARCH_RUNNING,
    SEARCH_DONE,
} search_t;

static library_list_t disks;
static library_list_t games;
static disk_label_t label;          // Of the next disk, if that is being read
static bool reading_disk;
static card_walk_t walk;            // Only one is open at a time
static search_t search;
static bool searched_all_roms;
static bool searching_all_roms;
static bool read_failed;            // Something may be missing

static void list_clear (library_list_t *list) {
    for (int i = 0; i < list->count; i++) {
        free(list->items[i].path);
    }
    free(list->items);
    *list = (library_list_t) {0};
}

/** Takes ownership of path. */
static void list_add (library_list_t *list, char *path, int64_t size) {
    if (path && list->count == list->capacity) {
        int capacity = list->capacity ? list->capacity * 2 : 16;
        library_file_t *items = realloc(list->items, capacity * sizeof(library_file_t));
        if (!items) {
            free(path);
            return;
        }
        list->items = items;
        list->capacity = capacity;
    }
    if (path) {
        list->items[list->count++] = (library_file_t) { .path = path, .size = size };
    }
}

static bool is_searched_folder (const card_walk_t *walk) {
    const char *name = walk->directory.name;
    if (name[0] == '.' || walk->directory.is_hidden) {
        return false;
    }
    // The menu's own folder is large and has no games.
    if (strcmp(strip_fs_prefix(walk->folder), "/") == 0 && strcasecmp(name, "menu") == 0) {
        return false;
    }
    return strcasecmp(name, "ED64") != 0 && strcasecmp(name, "ED64P") != 0 && strcasecmp(name, SAVES_FOLDER) != 0;
}

static void note_failure (const char *folder, bool is_permanent) {
    read_failed |= !is_permanent;
}

/** Likely folders come first, a card can have thousands of files for other consoles. */
static void walk_start (const char *storage_prefix) {
    walk.enters = is_searched_folder;
    walk.priority = disk_match_folder_priority;
    walk.fails = note_failure;
    card_walk_start(&walk, storage_prefix);
}

/** Read a bit of the next disk. */
static void read_disk (void) {
    library_file_t *file = &disks.items[disks.next];
    if (!reading_disk) {
        path_t *path = path_create(file->path);
        disk_label_open(&label, path);
        path_free(path);
        reading_disk = true;
    }
    if (disk_label_poll(&label)) {
        file->disk = label.disk;
        file->read = label.err == DISK_OK;
        read_failed |= label.err == DISK_ERR_IO;
        reading_disk = false;
        disks.next++;
    }
}

static void read_game (library_file_t *file) {
    file->read = rom_info_read_code(file->path, file->game_code, &file->version) == ROM_OK;
    read_failed |= !file->read && file->size >= ROM_SIZE_MIN;
}

void disk_library_forget (void) {
    if (reading_disk) {
        disk_label_close(&label);
        reading_disk = false;
    }
    card_walk_stop(&walk);
    list_clear(&disks);
    list_clear(&games);
    search = SEARCH_NONE;
    searched_all_roms = false;
    searching_all_roms = false;
    read_failed = false;
}

void disk_library_retry_after_error (void) {
    if (read_failed && search == SEARCH_DONE && !searching_all_roms) {
        disk_library_forget();
    }
}

bool disk_library_poll (const char *storage_prefix, int budget_us) {
    uint64_t start = get_ticks_us();

    if (search == SEARCH_NONE) {
        walk_start(storage_prefix);
        search = SEARCH_RUNNING;
    }
    while (search != SEARCH_DONE && get_ticks_us() - start < (uint64_t)budget_us) {
        if (disks.next < disks.count) {
            read_disk();
        } else if (games.next < games.count) {
            read_game(&games.items[games.next++]);
        } else if (card_walk_step(&walk)) {
            const char *name = walk.directory.name;
            if (game_type_is_disk(name)) {
                list_add(&disks, card_walk_join(walk.folder, name), walk.directory.size);
            } else if (game_type_is_rom(name) && disk_match_name_is_likely(name)) {
                list_add(&games, card_walk_join(walk.folder, name), walk.directory.size);
            }
        } else if (!walk.running) {
            card_walk_stop(&walk);
            search = SEARCH_DONE;
        }
    }
    return search == SEARCH_DONE;
}

bool disk_library_likely_folders_done (void) {
    if (search == SEARCH_DONE) {
        return true;
    }
    if (search == SEARCH_NONE || disks.next < disks.count || (walk.directory.state && disk_match_folder_priority(walk.folder) > 0)) {
        return false;
    }
    for (int i = 0; i < walk.count; i++) {
        if (disk_match_folder_priority(walk.folders[i].path) > 0) {
            return false;
        }
    }
    return true;
}

bool disk_library_poll_all_roms (const char *storage_prefix, const disk_info_t *disk, int budget_us) {
    if (searched_all_roms) {
        return true;
    }
    if (!searching_all_roms) {
        walk_start(storage_prefix);
        searching_all_roms = true;
    }

    uint64_t start = get_ticks_us();
    while (walk.running && get_ticks_us() - start < (uint64_t)budget_us) {
        if (!card_walk_step(&walk) || !game_type_is_rom(walk.directory.name) || disk_match_name_is_likely(walk.directory.name)) {
            continue;
        }
        library_file_t file = { .path = card_walk_join(walk.folder, walk.directory.name), .size = walk.directory.size };
        if (file.path) {
            read_game(&file);
        }
        if (!file.read || !disk_match_game_title(file.game_code)) {
            free(file.path);
            continue;
        }
        int before = games.count;
        list_add(&games, file.path, file.size);
        if (games.count > before) {
            games.items[before] = file;
            games.next = games.count;
        }
        if (disk_library_find_game(disk)) {
            // The walk goes on from here when another game is needed.
            return true;
        }
    }
    if (walk.running) {
        return false;
    }
    card_walk_stop(&walk);
    searching_all_roms = false;
    searched_all_roms = true;
    return true;
}

static int game_score (const library_file_t *game, const disk_info_t *disk) {
    if (!game->read) {
        return 0;
    }
    return disk_match_game_score(disk, game->game_code, game->version, game->size, file_basename(game->path));
}

const char *disk_library_find_game (const disk_info_t *disk) {
    int best_score = 0;
    const char *best = NULL;
    for (int i = 0; i < games.count; i++) {
        int score = game_score(&games.items[i], disk);
        if (score > best_score || (score > 0 && score == best_score && strcmp(games.items[i].path, best) < 0)) {
            best_score = score;
            best = games.items[i].path;
        }
    }
    return best;
}

bool disk_library_has_perfect_game (const disk_info_t *disk) {
    for (int i = 0; i < games.count; i++) {
        if (game_score(&games.items[i], disk) == DISK_GAME_SCORE_PERFECT) {
            return true;
        }
    }
    return false;
}

const char *disk_library_next_game (const disk_info_t *disk, const char *path) {
    int current = -1;
    for (int i = 0; i < games.count; i++) {
        if (strcmp(games.items[i].path, path) == 0) {
            current = i;
        }
    }
    for (int step = 1; step <= games.count; step++) {
        const library_file_t *game = &games.items[(current + step) % games.count];
        if (game_score(game, disk) > 0) {
            return strcmp(game->path, path) == 0 ? NULL : game->path;
        }
    }
    return NULL;
}

int disk_library_disk_count (void) {
    return disks.next;
}

const char *disk_library_find_disk (const char game_code[4], uint8_t version, int64_t size, bool *perfect) {
    library_file_t game = { .path = "", .size = size, .read = true, .version = version };
    memcpy(game.game_code, game_code, sizeof(game.game_code));

    int best_score = 0;
    const char *best = NULL;
    for (int i = 0; i < disks.count; i++) {
        const library_file_t *disk = &disks.items[i];
        int score = disk->read ? game_score(&game, &disk->disk) : 0;
        if (score > 0 && disk->disk.region == DISK_REGION_DEVELOPMENT) {
            score = 1;
        }
        if (score > best_score || (score > 0 && score == best_score && strcmp(disk->path, best) < 0)) {
            best_score = score;
            best = disk->path;
        }
    }
    *perfect = best_score == DISK_GAME_SCORE_PERFECT;
    return best;
}

const char *disk_library_find_moved_disk (const char *path) {
    const char *name = file_basename((char *)path);
    for (int i = 0; i < disks.count; i++) {
        if (strcasecmp(file_basename(disks.items[i].path), name) == 0) {
            return disks.items[i].path;
        }
    }
    return NULL;
}

int disk_library_find_set (const char *path, const disk_info_t *disk, const char *paths[], int max) {
    const char *best[DISK_SET_MAX] = {0};
    int best_score[DISK_SET_MAX] = {0};

    for (int i = 0; i < disks.count; i++) {
        int position;
        int score = disks.items[i].read ? disk_match_set_score(disk, path, &disks.items[i].disk, disks.items[i].path, &position) : 0;
        if (score > 0 && score > best_score[position - 1]) {
            best_score[position - 1] = score;
            best[position - 1] = disks.items[i].path;
        }
    }

    int count = 0;
    for (int i = 0; i < DISK_SET_MAX && count < max; i++) {
        if (best[i]) {
            paths[count++] = best[i];
        }
    }
    return count;
}

bool disk_library_game_fits (const char *rom_path, const disk_info_t *disk) {
    library_file_t game = { .path = (char *)rom_path, .size = file_get_size((char *)rom_path) };
    read_game(&game);
    return game_score(&game, disk) > 0;
}
