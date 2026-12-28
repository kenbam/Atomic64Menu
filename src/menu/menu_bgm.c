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

#include "menu_paths.h"
#include "menu_bgm.h"
#include "menu_state.h"
#include "mp3_player.h"
#include "path.h"
#include "utils/fs.h"

#define PLAYLIST_LINGER_MS  (1500)      // The song of a closed playlist goes on this long
#define RETRY_MS            (5000)      // After a read error

static const char *default_songs[] = {
    "/" MENU_DIR "/music/menu.wav64",
    "/" MENU_DIR "/music/menu.mp3",
    "/" MENU_DIR "/music/bgm.wav64",
    "/" MENU_DIR "/music/bgm.mp3",
};
#define DEFAULT_SONGS   (sizeof(default_songs) / sizeof(default_songs[0]))
#define SONG_CHOICES    (2 + DEFAULT_SONGS)

static bool player_open = false;
static bool searching = true;
static uint64_t search_at_ms = 0;
static size_t next_choice = 0;
static bool read_failed = false;        // During the search
static bool from_playlist = false;      // The song that is loaded
static char old_song[64] = "";          // What to do with one that was left out

/** The songs to try, best first. */
static const char *get_choice (const menu_t *menu, size_t choice) {
    switch (choice) {
        case 0: return menu->runtime_bgm_override_file;
        case 1: return menu->settings.bgm_file;
        default: return default_songs[choice - 2];
    }
}

static void start_search (uint32_t delay_ms) {
    searching = true;
    search_at_ms = get_ticks_ms() + delay_ms;
    next_choice = 0;
    read_failed = false;
    old_song[0] = '\0';
}

const char *menu_bgm_get_old_song (void) {
    return old_song[0] ? old_song : NULL;
}

static void close_player (void) {
    if (player_open) {
        mp3player_deinit();
        player_open = false;
    }
    from_playlist = false;
}

/** The song goes on if it is this file. */
static mp3player_err_t load_file (char *path) {
    const char *loaded = mp3player_get_path();
    if (loaded && strcasecmp(loaded, path) == 0) {
        return MP3PLAYER_OK;
    }
    return file_exists(path) ? mp3player_load(path) : MP3PLAYER_ERR_NO_FILE;
}

static mp3player_err_t open_player (void) {
    mp3player_err_t err = player_open ? MP3PLAYER_OK : mp3player_init();
    player_open = err == MP3PLAYER_OK;
    return err;
}

static mp3player_err_t load_song (const menu_t *menu, const char *file) {
    mp3player_err_t err = open_player();
    if (err != MP3PLAYER_OK) {
        return err;
    }

    char *path = path_resolve(menu->storage_prefix, menu->storage_prefix, file);
    if (!path) {
        return MP3PLAYER_ERR_NO_FILE;
    }
    err = load_file(path);
    if (err == MP3PLAYER_ERR_OLD_FILE) {
        snprintf(old_song, sizeof(old_song), "Convert again: %s", file_basename(path));
    }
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
            from_playlist = file == menu->runtime_bgm_override_file;
            searching = false;
        } else if (err != MP3PLAYER_ERR_NO_FILE) {
            debugf("Menu music: can't play %s (%d)\n", file, err);
            read_failed |= err != MP3PLAYER_ERR_INVALID_FILE && err != MP3PLAYER_ERR_OLD_FILE;
        }
        return;
    }

    close_player();
    searching = false;
    if (read_failed) {
        start_search(RETRY_MS);
    }
}

void menu_bgm_poll (menu_t *menu) {
    if (menu->bgm_reload_requested) {
        menu->bgm_reload_requested = false;
        // Another playlist often follows, maybe with the same song.
        bool playlist_closed = from_playlist && !menu->runtime_bgm_override_file;
        start_search(playlist_closed ? PLAYLIST_LINGER_MS : 0);
    }

    bool allowed = menu->settings.bgm_enabled &&
        !menu->safe_start &&
        menu->mode != MENU_MODE_MUSIC_PLAYER &&
        menu->mode != MENU_MODE_FAULT &&
        menu->mode != MENU_MODE_BOOT &&
        menu->next_mode != MENU_MODE_BOOT;
    if (!allowed) {
        if (player_open) {
            mp3player_stop();
        }
        return;
    }

    if (searching && get_ticks_ms() >= search_at_ms) {
        find_song(menu);
    }
    if (!mp3player_get_path()) {
        return;
    }

    mp3player_err_t err = mp3player_is_playing() ? MP3PLAYER_OK : mp3player_play();
    if (err == MP3PLAYER_OK) {
        err = mp3player_process();
    }
    if (err != MP3PLAYER_OK) {
        debugf("Menu music: stopped by an error (%d)\n", err);
        close_player();
        start_search(RETRY_MS);
    }
}

void menu_bgm_deinit (void) {
    close_player();
    start_search(0);
}
