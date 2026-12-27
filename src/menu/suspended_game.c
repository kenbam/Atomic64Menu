/**
 * @file suspended_game.c
 * @brief Which games are suspended, and where their states are
 * @ingroup menu
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "suspended_game.h"
#include "utils/fs.h"
#include "utils/safe_file.h"

#define DIRECTORY           "menu/suspended"
#define NEW_EXTENSION       "state"
#define USED_EXTENSION      "used"
#define PATH_LENGTH         (128)

static char directory[64];


static void get_path (const state_game_t *game, const char *extension, char out[PATH_LENGTH]) {
    const uint32_t *rom = game->rom;
    snprintf(out, PATH_LENGTH, "%s/%c%c%c%c-%02X-%08lX%08lX.%s", directory, (char) (rom[2]), (char) (rom[3] >> 24),
        (char) (rom[3] >> 16), (char) (rom[3] >> 8), (uint8_t) (rom[3]), rom[0], rom[1], extension);
    for (char *letter = out + strlen(directory) + 1; *letter; letter++) {
        // Homebrew can have anything in its header
        if ((*letter < '-') || (*letter > 'z') || strchr("/:<>?\\|\"*", *letter)) {
            *letter = '_';
        }
    }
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

void suspended_game_init (const char *storage_prefix) {
    snprintf(directory, sizeof(directory), "%s" DIRECTORY, storage_prefix);
}

state_file_err_t suspended_game_keep (time_t now, state_progress_t *progress) {
    state_header_t header;
    if (!state_file_is_waiting(&header)) {
        return STATE_FILE_MISSING;
    }
    state_game_t game;
    memcpy(game.rom, header.rom, sizeof(game.rom));

    char path[PATH_LENGTH], used_path[PATH_LENGTH];
    get_path(&game, NEW_EXTENSION, path);
    get_path(&game, USED_EXTENSION, used_path);
    directory_create(directory);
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
    found.other_version = (err == STATE_FILE_ERR_OTHER_VERSION);
    found.damaged = (err == STATE_FILE_ERR_DAMAGED);
    if (err == STATE_FILE_OK) {
        found.found = true;
        found.when = header.suspended_at;
        found.save_changed = save && save->size && !is_same_save(save, header.save);
    }
    return found;
}

state_file_err_t suspended_game_load (const rom_info_t *rom_info, state_progress_t *progress) {
    state_game_t game = get_game(rom_info);
    char path[PATH_LENGTH];
    state_header_t header;
    bool used;
    state_file_err_t err = find(&game, path, &header, &used);
    return (err == STATE_FILE_OK) ? state_file_load(path, &game, &header, progress) : err;
}

void suspended_game_set_used (const rom_info_t *rom_info) {
    state_game_t game = get_game(rom_info);
    char path[PATH_LENGTH], used_path[PATH_LENGTH];
    get_path(&game, NEW_EXTENSION, path);
    get_path(&game, USED_EXTENSION, used_path);
    if (file_exists(path)) {
        file_rename(path, used_path);
    }
}
