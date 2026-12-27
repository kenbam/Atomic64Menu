/**
 * @file game_check.c
 * @brief Which games of the history, the favorites and the playtime are still on the card
 * @ingroup menu
 */

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <fatfs/ff.h>
#include <libdragon.h>

#include "game_check.h"
#include "name_blocks.h"
#include "utils/fs.h"
#include "utils/hash.h"

#define GAMES_MAX   (512)
#define GAMES_STEP  (64)
#define SLICE_US    (2000)
#define RETRY_US    (5000000)   // After a read error

typedef enum {
    GAME_UNKNOWN,
    GAME_THERE,
    GAME_MISSING,
} game_state_t;

typedef struct {
    char *path;                 // Without the prefix of the card
    uint64_t key;
    uint64_t folder_key;
    game_state_t state;
} game_t;

static game_t *games = NULL;
static name_block_t *paths = NULL;      // The first games are added between the covers of Discover
static int count = 0;
static int next_game = 0;

static directory_t directory;
static uint64_t folder_key;     // With the slash at the end
static uint64_t failed_at = 0;

/** FAT doesn't tell upper and lower case apart. */
static uint64_t add_to_key (uint64_t key, const char *text, size_t length) {
    for (size_t i = 0; i < length; i++) {
        key = (key ^ (uint8_t)tolower((uint8_t)text[i])) * FNV1A_64_PRIME;
    }
    return key;
}

static size_t folder_length (const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash - path + 1 : 0;
}

static game_state_t get_first_state (const char *path) {
    // FatFs lists a longer name as a short one, such as GAME~1.Z64.
    size_t length = folder_length(path);
    return length > 0 && strlen(path + length) < sizeof(((FILINFO *)0)->fname) ? GAME_UNKNOWN : GAME_THERE;
}

int game_check_add (const char *path) {
    path = strip_fs_prefix((char *)path);
    uint64_t key = add_to_key(FNV1A_64_OFFSET_BASIS, path, strlen(path));
    for (int i = 0; i < count; i++) {
        if (games[i].key == key) {
            return i;
        }
    }
    if (count == GAMES_MAX) {
        return -1;
    }
    if (count % GAMES_STEP == 0) {
        game_t *more = realloc(games, (count + GAMES_STEP) * sizeof(*games));
        if (!more) {
            return -1;
        }
        games = more;
    }
    char *copy = name_blocks_add(&paths, path);
    if (!copy) {
        return -1;
    }
    games[count] = (game_t) {
        .path = copy,
        .key = key,
        .folder_key = add_to_key(FNV1A_64_OFFSET_BASIS, path, folder_length(path)),
        .state = get_first_state(path),
    };
    directory_close(&directory);    // Its name may have gone by already
    return count++;
}

/** Set what is still unknown in the folder. */
static void finish_folder (game_state_t state) {
    for (int i = next_game; i < count; i++) {
        if (games[i].state == GAME_UNKNOWN && games[i].folder_key == folder_key) {
            games[i].state = state;
        }
    }
}

/** After an error. */
static void handle_error (void) {
    if (directory.is_damaged || directory.has_bad_name) {
        finish_folder(GAME_THERE);
    } else {
        failed_at = get_ticks_us();
    }
}

static void open_folder (void) {
    game_t *game = &games[next_game];
    folder_key = game->folder_key;
    size_t length = folder_length(game->path);
    size_t end = length > 1 ? length - 1 : length;      // The root keeps its slash
    char kept = game->path[end];
    game->path[end] = '\0';
    directory_result_t result = directory_open(&directory, game->path);
    game->path[end] = kept;

    if (result == DIRECTORY_MISSING) {
        finish_folder(GAME_MISSING);
    } else if (result == DIRECTORY_ERROR) {
        handle_error();
    }
}

static void read_entry (void) {
    directory_result_t result = directory_next(&directory);
    if (result == DIRECTORY_ERROR) {
        handle_error();
        return;
    }
    if (result == DIRECTORY_COMPLETE) {
        finish_folder(GAME_MISSING);
        return;
    }
    if (directory.is_directory) {
        return;
    }
    uint64_t key = add_to_key(folder_key, directory.name, strlen(directory.name));
    for (int i = next_game; i < count; i++) {
        if (games[i].key == key) {
            games[i].state = GAME_THERE;
            return;
        }
    }
}

bool game_check_poll (void) {
    uint64_t start = get_ticks_us();
    if (failed_at != 0 && start - failed_at < RETRY_US) {
        return true;
    }
    failed_at = 0;
    while (failed_at == 0 && get_ticks_us() - start < SLICE_US) {
        if (directory.state) {
            read_entry();
            continue;
        }
        while (next_game < count && games[next_game].state != GAME_UNKNOWN) {
            next_game++;
        }
        if (next_game == count) {
            return true;
        }
        open_folder();
    }
    return false;
}

bool game_check_is_missing (int number) {
    return number >= 0 && games[number].state == GAME_MISSING;
}

void game_check_forget (void) {
    directory_close(&directory);
    next_game = 0;
    for (int i = 0; i < count; i++) {
        games[i].state = get_first_state(games[i].path);
    }
}
