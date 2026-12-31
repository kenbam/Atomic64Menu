/**
 * @file suspended_game.c
 * @brief Which games are suspended, and where their states are
 * @ingroup menu
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <rdk.h>

#include "menu_paths.h"
#include "players.h"
#include "suspended_game.h"
#include "utils/fs.h"
#include "utils/safe_file.h"

#define NEW_EXTENSION       "state"
#define USED_EXTENSION      "used"
#define PATH_LENGTH         (160)
#define APART_FOLDER        "sd:/" SUSPENDED_APART

_Static_assert(sizeof("sd:/" MENU_DIR_PLAYERS "/") + PLAYER_FOLDER_LENGTH + sizeof(SUSPENDED_FOLDER) <= PLACES_LENGTH, "PLACES_LENGTH");

static char places[PLACES_LENGTH];


/** All names have 16 to 30 letters, see save_history.c for the reason. */
static void get_path_in (const char *folder, const state_game_t *game, const char *extension, char out[PATH_LENGTH]) {
    const uint32_t *rom = game->rom;
    snprintf(out, PATH_LENGTH, "%s/%c%c%c%c-%02X-%08lX%08lX.%s", folder, (char) (rom[2]), (char) (rom[3] >> 24),
        (char) (rom[3] >> 16), (char) (rom[3] >> 8), (uint8_t) (rom[3]), (unsigned long) (rom[0]), (unsigned long) (rom[1]), extension);
    for (char *letter = out + strlen(folder) + 1; *letter; letter++) {
        // Homebrew can have anything in its header
        if ((*letter < '-') || (*letter > 'z') || strchr("/:<>?\\|\"*", *letter)) {
            *letter = '_';
        }
    }
}

static void get_path (const state_game_t *game, const char *extension, char out[PATH_LENGTH]) {
    get_path_in(places, game, extension, out);
}

static state_game_t get_game (const rom_info_t *rom_info) {
    const uint8_t *code = (const uint8_t *) (rom_info->game_code);
    return (state_game_t) {
        .rom = { rom_info->check_code >> 32, rom_info->check_code, code[0],
            (code[1] << 24) | (code[2] << 16) | (code[3] << 8) | rom_info->version },
        .memory_size = get_memory_size(),
    };
}

/** Finds the state that counts, and how to call it. */
static state_file_err_t find (const state_game_t *game, char path[PATH_LENGTH], state_header_t *header, bool *used) {
    *used = false;
    get_path(game, NEW_EXTENSION, path);
    state_file_err_t err = state_file_look(path, game, header);
    if (err == STATE_FILE_MISSING) {
        *used = true;
        get_path(game, USED_EXTENSION, path);
        err = state_file_look(path, game, header);
    }
    return err;
}

/** The save on the SD card has to be the one that the game had. */
static bool is_same_save (const game_save_t *save, state_checksum_t expected) {
    uint8_t *data = malloc(save->size);
    FILE *f = data ? fopen(save->path, "rb") : NULL;
    state_checksum_t checksum = { 0, 0 };
    if (f) {
        setbuf(f, NULL);
        if (fread(data, save->size, 1, f) == 1) {
            state_checksum_add(&checksum, (const uint32_t *) (data), save->size);
        }
        fclose(f);
    }
    free(data);
    return state_checksum_is_same(checksum, expected);
}

void suspended_game_use_folder (const char *path) {
    snprintf(places, sizeof(places), "%s", path);
}

const char *suspended_game_get_folder (void) {
    return places;
}

state_origin_t suspended_game_get_origin (size_t rom_size) {
    state_origin_t origin = { .rom_file = state_file_describe_rom(rom_size) };
    strcpy(origin.places, places);
    return origin;
}

/** Cuts the folder of the player out of the folder for the places. Returns false if it isn't one. */
static bool get_player_folder (const char *folder, char out[PLACES_LENGTH]) {
    snprintf(out, PLACES_LENGTH, "%s", folder);
    char *end = strrchr(out, '/');
    if (!end || strcmp(end + 1, SUSPENDED_FOLDER) != 0) {
        return false;
    }
    *end = '\0';
    return true;
}

/** With the name of the folder that is missing. */
static void get_apart_folder (const char *player_folder, char out[PATH_LENGTH]) {
    const char *name = strrchr(player_folder, '/');
    name = name ? name + 1 : player_folder;
    snprintf(out, PATH_LENGTH, "%s/%s", APART_FOLDER, name[0] ? name : "Unknown player");
    for (char *letter = out + sizeof(APART_FOLDER); *letter; letter++) {
        if (*letter < ' ' || *letter > '~' || strchr("/:<>?\\|\"*", *letter)) {
            *letter = '_';
        }
    }
}

state_file_err_t suspended_game_keep (time_t now, state_progress_t *progress, bool *apart) {
    *apart = false;
    state_header_t header;
    if (!state_file_is_waiting(&header)) {
        return STATE_FILE_MISSING;
    }
    state_game_t game;
    memcpy(game.rom, header.rom, sizeof(game.rom));

    // Only what the state says counts. The list of players may be damaged, or somebody else may be chosen.
    char folder[PATH_LENGTH], player_folder[PLACES_LENGTH];
    snprintf(folder, sizeof(folder), "%.*s", PLACES_LENGTH - 1, header.origin.places);
    char path[PATH_LENGTH], used_path[PATH_LENGTH];
    bool known = get_player_folder(folder, player_folder);
    if (!known || !directory_exists(player_folder)) {
        if (known && !file_is_missing(player_folder)) {
            return STATE_FILE_ERR_CARD;
        }
        *apart = true;
        get_apart_folder(player_folder, folder);
    }
    get_path_in(folder, &game, NEW_EXTENSION, path);
    get_path_in(folder, &game, USED_EXTENSION, used_path);
    directory_create(folder);
    state_file_err_t err = state_file_keep(path, now, progress);
    if ((err == STATE_FILE_OK) && file_drop_second_name(used_path, path)) {
        file_delete(used_path);
    }
    return err;
}

suspended_game_t suspended_game_find (const rom_info_t *rom_info, const game_save_t *save) {
    state_game_t game = get_game(rom_info);
    char path[PATH_LENGTH];
    state_header_t header;
    suspended_game_t found = { 0 };
    state_file_err_t err = find(&game, path, &header, &found.used);
    found.exists = (err != STATE_FILE_MISSING);
    found.other_version = (err == STATE_FILE_ERR_OTHER_VERSION);
    found.damaged = (err == STATE_FILE_ERR_DAMAGED);
    if (err == STATE_FILE_OK) {
        found.found = true;
        found.when = header.suspended_at;
        found.save_changed = save && save->size && !is_same_save(save, header.save);
    }
    return found;
}

const char *suspended_game_get_warning (const suspended_game_t *place, bool uses_pak) {
    if (place->save_changed) {
        return "You have a newer save.\n\nIf you continue from here, the game may replace it with an older one.\n\nA: Continue anyway\nB: Back";
    }
    return uses_pak ? "If the Controller Pak has newer saves, the game may replace them with older ones.\n\nA: Continue\nB: Back" : NULL;
}

state_file_err_t suspended_game_load (const rom_info_t *rom_info, const state_rom_file_t *rom_file, state_progress_t *progress) {
    state_game_t game = get_game(rom_info);
    game.file = *rom_file;
    char path[PATH_LENGTH];
    state_header_t header;
    bool used;
    state_file_err_t err = find(&game, path, &header, &used);
    if (err == STATE_FILE_OK) {
        err = state_file_load(path, &game, &header, progress);
    }
    if (err == STATE_FILE_OK && !used) {
        char used_path[PATH_LENGTH];
        get_path(&game, USED_EXTENSION, used_path);
        if (!file_rename(path, used_path)) {
            // The menu would offer it first again, after the player went on from it
            state_file_forget_waiting();
            err = STATE_FILE_ERR_CARD;
        }
    }
    return err;
}
