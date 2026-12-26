/**
 * @file library_check.c
 * @brief Which games of the library are still on the card
 * @ingroup menu
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fatfs/ff.h>
#include <libdragon.h>

#include "library_check.h"
#include "library_index.h"

#define SLICE_US            (2000)
#define RETRY_US            (1000000)   // After a read error of the library. Doubles each time.
#define RETRY_MAX_US        (16000000)

typedef enum {
    GAME_UNKNOWN,
    GAME_THERE,         // Or its folder can't be read
    GAME_MISSING,
} game_state_t;

static uint8_t *states = NULL;
static int missing_count = 0;
static int next_game = 0;

static DIR directory;
static bool is_open = false;
static char folder[256];                // As in the library, without a slash at the end

static void continue_loading (void) {
    static uint64_t wait = RETRY_US;
    static uint64_t failed_at = 0;
    uint64_t now = get_ticks_us();
    if (failed_at != 0 && now - failed_at < wait) {
        return;
    }
    if (library_index_continue()) {
        failed_at = 0;
        wait = RETRY_US;
    } else {
        wait = failed_at != 0 && wait < RETRY_MAX_US ? 2 * wait : wait;
        failed_at = now;
    }
}

static void set_state (int game, game_state_t state) {
    if ((states[game] == GAME_MISSING) != (state == GAME_MISSING)) {
        missing_count += state == GAME_MISSING ? 1 : -1;
        library_index_forget_twins(game);
    }
    states[game] = state;
}

/** Set what is still unknown in the folder. */
static void finish_folder (game_state_t state) {
    size_t length = strlen(folder);
    for (int i = next_game; i < library_index_count(); i++) {
        if (states[i] != GAME_UNKNOWN) {
            continue;
        }
        const char *path = library_index_text(library_index_get(i)->path);
        if (strncmp(path, folder, length) != 0 || (length > 0 && path[length] != '/')) {
            continue;
        }
        const char *name = path + length + (length > 0 ? 1 : 0);
        if (!strchr(name, '/')) {
            // FatFs lists a longer name as a short one, such as GAME~1.Z64.
            set_state(i, strlen(name) < sizeof(((FILINFO *)0)->fname) ? state : GAME_THERE);
        }
    }
}

static void open_folder (void) {
    const char *path = library_index_text(library_index_get(next_game)->path);
    const char *slash = strrchr(path, '/');
    size_t length = slash ? slash - path : 0;
    if (length >= sizeof(folder)) {
        set_state(next_game, GAME_THERE);
        return;
    }
    memcpy(folder, path, length);
    folder[length] = '\0';

    char full_path[sizeof(folder) + 1];
    snprintf(full_path, sizeof(full_path), "/%s", folder);
    FRESULT result = f_opendir(&directory, full_path);
    is_open = result == FR_OK;
    if (!is_open) {
        finish_folder(result == FR_NO_PATH || result == FR_NO_FILE ? GAME_MISSING : GAME_THERE);
    }
}

static void read_entry (void) {
    static FILINFO info;
    FRESULT result = f_readdir(&directory, &info);
    if (result != FR_OK || info.fname[0] == '\0') {
        f_closedir(&directory);
        is_open = false;
        finish_folder(result == FR_OK ? GAME_MISSING : GAME_THERE);
        return;
    }
    if (!(info.fattrib & AM_DIR)) {
        char path[sizeof(folder) + sizeof(info.fname)];
        snprintf(path, sizeof(path), "%s/%s", folder, info.fname);
        int game = library_index_find(path, 0);
        if (game >= 0) {
            set_state(game, GAME_THERE);
        }
    }
}

bool library_check_poll (void) {
    int count = library_index_count();
    if (count == 0) {
        continue_loading();
        return true;
    }
    if (!states) {
        states = calloc(count, 1);
        if (!states) {
            return true;
        }
    }
    uint64_t start = get_ticks_us();
    while (get_ticks_us() - start < SLICE_US) {
        if (is_open) {
            read_entry();
            continue;
        }
        while (next_game < count && states[next_game] != GAME_UNKNOWN) {
            next_game++;
        }
        if (next_game == count) {
            return true;
        }
        open_folder();
    }
    return false;
}

bool library_check_is_missing (int game) {
    return states && states[game] == GAME_MISSING;
}

static void set_path_state (const char *path, game_state_t state) {
    int game = states ? library_index_find(path, 0) : -1;
    if (game >= 0) {
        set_state(game, state);
    }
}

void library_check_set_missing (const char *path) {
    set_path_state(path, GAME_MISSING);
}

void library_check_set_there (const char *path) {
    set_path_state(path, GAME_THERE);
}

int library_check_missing_count (void) {
    return missing_count;
}
