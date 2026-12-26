/**
 * @file menu_bgm.c
 * @brief Background music subsystem
 * @ingroup menu
 */

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <libdragon.h>

#include "menu_bgm.h"
#include "menu_state.h"
#include "mp3_player.h"
#include "path.h"
#include "utils/fs.h"

static const char *default_songs[] = {
    "/menu/music/menu.wav64",
    "/menu/music/menu.mp3",
    "/menu/music/bgm.wav64",
    "/menu/music/bgm.mp3",
};
#define DEFAULT_SONGS   (sizeof(default_songs) / sizeof(default_songs[0]))
#define SONG_CHOICES    (1 + DEFAULT_SONGS)

static bool player_open = false;
static bool searching = true;
static size_t next_choice = 0;

/** The songs to try, best first. */
static const char *get_choice (const menu_t *menu, size_t choice) {
    if (choice == 0) {
        return menu->runtime_bgm_override_file ? menu->runtime_bgm_override_file : menu->settings.bgm_file;
    }
    return default_songs[choice - 1];
}

static void start_search (void) {
    searching = true;
    next_choice = 0;
}

static void close_player (void) {
    if (player_open) {
        mp3player_deinit();
        player_open = false;
    }
}

static mp3player_err_t load_file (char *path) {
    return file_exists(path) ? mp3player_load(path) : MP3PLAYER_ERR_NO_FILE;
}

static mp3player_err_t load_song (const menu_t *menu, const char *file) {
    if (!player_open) {
        mp3player_err_t err = mp3player_init();
        if (err != MP3PLAYER_OK) {
            return err;
        }
        player_open = true;
    }

    char *path = path_resolve(menu->storage_prefix, menu->storage_prefix, file);
    if (!path) {
        return MP3PLAYER_ERR_NO_FILE;
    }
    mp3player_err_t err = load_file(path);
    char *extension = strrchr(path, '.');
    if (err != MP3PLAYER_OK && extension && strcasecmp(extension, ".wav64") == 0) {
        // The file it was converted from usually sits next to it.
        strcpy(extension, ".mp3");
        if (load_file(path) == MP3PLAYER_OK) {
            err = MP3PLAYER_OK;
        }
    }
    free(path);
    return err;
}

/** Try one song per frame. */
static void find_song (const menu_t *menu) {
    while (next_choice < SONG_CHOICES) {
        const char *file = get_choice(menu, next_choice++);
        if (!file || file[0] == '\0') {
            continue;
        }
        mp3player_err_t err = load_song(menu, file);
        if (err == MP3PLAYER_OK) {
            mp3player_set_loop(true);
            searching = false;
        } else if (err != MP3PLAYER_ERR_NO_FILE) {
            debugf("Menu music: can't play %s (%d)\n", file, err);
            close_player();
            searching = false;
        }
        return;
    }

    close_player();
    searching = false;
}

void menu_bgm_poll (menu_t *menu) {
    if (menu->bgm_reload_requested) {
        menu->bgm_reload_requested = false;
        close_player();
        start_search();
    }

    bool allowed = menu->settings.bgm_enabled &&
        menu->mode != MENU_MODE_MUSIC_PLAYER &&
        menu->mode != MENU_MODE_MANUAL_VIEWER &&
        menu->mode != MENU_MODE_BOOT &&
        menu->next_mode != MENU_MODE_BOOT;
    if (!allowed) {
        if (player_open) {
            mp3player_stop();
        }
        return;
    }

    if (searching) {
        find_song(menu);
    }
    if (!mp3player_is_loaded()) {
        return;
    }

    mp3player_err_t err = mp3player_is_playing() ? MP3PLAYER_OK : mp3player_play();
    if (err == MP3PLAYER_OK) {
        err = mp3player_process();
    }
    if (err != MP3PLAYER_OK) {
        debugf("Menu music: stopped by an error (%d)\n", err);
        close_player();
    }
}

void menu_bgm_deinit (void) {
    close_player();
    start_search();
}
