/**
 * @file game_check.c
 * @brief Which games of a list are still on the card, and which emulated ones have a picture next to them
 * @ingroup menu
 */

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <fatfs/ff.h>
#include <libdragon.h>

#include "game_check.h"
#include "game_type.h"
#include "name_blocks.h"
#include "utils/fs.h"
#include "utils/hash.h"

#define GAMES_MAX   (512)
#define PICTURES_MAX (128)      // More games, only for their pictures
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
    uint64_t picture_key;       // Of the PNG with the name of the game
    uint8_t state;              // A game_state_t
    uint8_t picture;            // A game_picture_t
} game_t;

static game_t *games = NULL;
static name_block_t *paths = NULL;      // The first games are added between the covers of Discover
static int count = 0;
static int picture_count = 0;           // Of them, only for their pictures
static int next_game = 0;

static directory_t directory;
static uint64_t folder_key;     // With the slash at the end
static uint64_t failed_at = 0;

/** FAT doesn't tell upper and lower case apart. */
static uint64_t add_to_key (uint64_t key, const char *text, size_t length) {
    for (size_t i = 0; i < length;) {
        uint32_t letter = (uint8_t)text[i++];
        if (letter < 0x80) {
            letter = toupper(letter);
        } else {
            // UTF-8. The first byte says how many follow, and has the first bits.
            int more = letter >= 0xF0 ? 3 : letter >= 0xE0 ? 2 : letter >= 0xC0 ? 1 : 0;
            letter &= 0x3F >> more;
            for (; more > 0 && i < length; more--) {
                letter = (letter << 6) | (text[i++] & 0x3F);
            }
            letter = ff_wtoupper(letter);
        }
        key = (key ^ letter) * FNV1A_64_PRIME;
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

/** What is known without the card. Other games have their pictures somewhere else. */
static game_picture_t get_first_picture (const char *path) {
    return !game_type_is_emulated(path) ? PICTURE_NONE : get_first_state(path) == GAME_UNKNOWN ? PICTURE_LATER : PICTURE_POSSIBLE;
}

static uint64_t get_picture_key (const char *path) {
    const char *ending = strrchr(path, '.');
    uint64_t key = add_to_key(FNV1A_64_OFFSET_BASIS, path, ending ? (size_t)(ending - path) : strlen(path));
    return add_to_key(key, ".png", 4);
}

static int add_game (const char *path, bool only_picture) {
    path = strip_fs_prefix((char *)path);
    uint64_t key = add_to_key(FNV1A_64_OFFSET_BASIS, path, strlen(path));
    for (int i = 0; i < count; i++) {
        if (games[i].key == key) {
            return i;
        }
    }
    if (only_picture ? picture_count == PICTURES_MAX : count - picture_count == GAMES_MAX) {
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
        .picture_key = get_picture_key(path),
        .state = get_first_state(path),
        .picture = get_first_picture(path),
    };
    directory_close(&directory);    // Its name may have gone by already
    picture_count += only_picture;
    return count++;
}

int game_check_add (const char *path) {
    return add_game(path, false);
}

int game_check_add_picture (const char *path) {
    return add_game(path, true);
}

/** Set what is still unknown in the folder. */
static void finish_folder (game_state_t state) {
    for (int i = next_game; i < count; i++) {
        if (games[i].folder_key != folder_key) {
            continue;
        }
        if (games[i].state == GAME_UNKNOWN) {
            games[i].state = state;
        }
        if (games[i].picture == PICTURE_LATER) {
            games[i].picture = state == GAME_MISSING ? PICTURE_NONE : PICTURE_POSSIBLE;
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
    size_t length = strlen(directory.name);
    if (length > 9 && strcasecmp(directory.name + length - 9, ".png.nimg") == 0) {
        length -= 5;
    }
    uint64_t key = add_to_key(folder_key, directory.name, length);
    if (length > 4 && strncasecmp(directory.name + length - 4, ".png", 4) == 0) {
        for (int i = next_game; i < count; i++) {
            if (games[i].picture_key == key && games[i].picture == PICTURE_LATER) {
                games[i].picture = PICTURE_POSSIBLE;
            }
        }
        return;
    }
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
        while (next_game < count && games[next_game].state != GAME_UNKNOWN && games[next_game].picture != PICTURE_LATER) {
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

game_picture_t game_check_get_picture (int number) {
    return number >= 0 ? games[number].picture : PICTURE_POSSIBLE;
}

bool game_check_is_failing (void) {
    return failed_at != 0;
}

void game_check_forget (void) {
    directory_close(&directory);
    next_game = 0;
    for (int i = 0; i < count; i++) {
        games[i].state = get_first_state(games[i].path);
        games[i].picture = get_first_picture(games[i].path);
    }
}
