#include <ctype.h>
#include <errno.h>
#include <stdint.h>
#include <inttypes.h>
#include <miniz.h>
#include <miniz_zip.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <fatfs/ff.h>
#include <libdragon.h>

#include "../cart_load.h"
#include "../disk_library.h"
#include "../fonts.h"
#include "../library_check.h"
#include "../library_index.h"
#include "../png_decoder.h"
#include "../rom_info.h"
#include "../ui_components/constants.h"
#include "../virtual_pak.h"
#include "utils/config_names.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "pak_file.h"
#include "views.h"
#include "../browser_entry.h"
#include "../browser_grid.h"
#include "../browser_history.h"
#include "../browser_search.h"
#include "../menu_paths.h"
#include "../read_ahead.h"
#include "../sound.h"
#include "../ui_clock.h"
#include "../wav64_file.h"

#define LETTER_TICKS        (12)    // How long the letter stays after the list stops
#define LETTER_ENTRIES      (60)    // Shorter lists don't show it
#define BROWSER_MAX_ENTRIES 16384

#define PLAYLIST_MAX_BYTES      (4 * 1024 * 1024)
#define PLAYLIST_MAX_LINE       (1200)
#define PLAYLIST_READ_BUFFER    (32 * 1024)
#define PLAYLIST_NO_MEMORY      "Not enough memory for this playlist"
#define MEMORY_RESERVE          (64 * 1024)     // For drawing, music and the page of a game
#define MEMORY_CHECK_ENTRIES    (64)

static const char *archive_extensions[] = { "zip", NULL };
static const char *cheat_extensions[] = {"cht", "cheats", "datel", "gameshark", NULL};
static const char *disk_extensions[] = { "ndd", NULL };
static const char *emulator_extensions[] = { "nes", "sfc", "smc", "gb", "gbc", "sms", "gg", "sg", "chf", NULL };
static const char *image_extensions[] = { "png", NULL };
static const char *music_extensions[] = { "mp3", "wav64", NULL };
static const char *n64_rom_extensions[] = { "z64", "n64", "v64", "rom", NULL };
static const char *patch_extensions[] = { "bps", "ips", "aps", "ups", "xdelta", NULL };
static const char *playlist_extensions[] = { "m3u", "m3u8", NULL };
// TODO: "eep", "sra", "srm", "fla" could be used if transfered from different flashcarts.
static const char *save_extensions[] = { "sav", NULL };
static const char *text_extensions[] = { "txt", "ini", "yml", "yaml", NULL };

static const char *hidden_root_paths[] = {
    "/menu.bin",
    "/menu",
    "/N64FlashcartMenu.n64",
    "/ED64",
    "/ED64P",
    "/sc64menu.n64",
    // Windows garbage
    "/System Volume Information",
    // macOS garbage
    "/.fseventsd",
    "/.Spotlight-V100",
    "/.Trashes",
    "/.VolumeIcon.icns",
    "/.metadata_never_index",
    NULL,
};


typedef struct {
    char *theme;
    char *bgm;
    char *bg;
    char *screensaver_logo;
    int viz_style;
    int viz_intensity;
    int text_panel_enabled;
    int text_panel_alpha;
    int grid_view;
} playlist_props_t;

#define PLAYLIST_PROPS_DEFAULT { NULL, NULL, NULL, NULL, -1, -1, -1, -1, -1 }

static void playlist_props_free(playlist_props_t *props) {
    if (!props) return;
    free(props->theme);
    free(props->bgm);
    free(props->bg);
    free(props->screensaver_logo);
    *props = (playlist_props_t)PLAYLIST_PROPS_DEFAULT;
}

static bool string_ends_with_ignore_case(const char *value, const char *suffix) {
    if (!value || !suffix) {
        return false;
    }
    size_t value_len = strlen(value);
    size_t suffix_len = strlen(suffix);
    if (suffix_len == 0 || suffix_len > value_len) {
        return false;
    }
    const char *tail = value + (value_len - suffix_len);
    for (size_t i = 0; i < suffix_len; i++) {
        char a = tail[i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') {
            a = (char)(a - 'A' + 'a');
        }
        if (b >= 'A' && b <= 'Z') {
            b = (char)(b - 'A' + 'a');
        }
        if (a != b) {
            return false;
        }
    }
    return true;
}

/** What macOS leaves next to each file. Opening one that is named like a ROM hangs the console. */
static bool is_macos_leftover(const char *name) {
    return strncmp(name, "._", 2) == 0;
}

/** Poll audio if a loop outside of drawing has run for a while since the last poll. */
static void browser_poll_audio(uint64_t *last_us) {
    if (get_ticks_us() - *last_us > 5000) {
        sound_poll_if_low();
        *last_us = get_ticks_us();
    }
}

struct substr { const char *str; size_t len; };
#define substr(str) ((struct substr){ str, sizeof(str) - 1 })

static const struct substr hidden_basenames[] = {
    substr("desktop.ini"), // Windows Explorer settings
    substr("Thumbs.db"),   // Windows Explorer thumbnails
    substr(".DS_Store"),   // macOS Finder settings
};
#define HIDDEN_BASENAMES_COUNT (sizeof(hidden_basenames) / sizeof(hidden_basenames[0]))

static uint32_t random_entry_state = 0x9E3779B9u;

typedef enum {
    RANDOM_MODE_ANY_GAME = 0,
    RANDOM_MODE_UNPLAYED = 1,
    RANDOM_MODE_UNDERPLAYED = 2,
    RANDOM_MODE_FAVORITES = 3,
    RANDOM_MODE_SMART = 4,
} browser_random_mode_t;

typedef struct {
    int index;
    uint64_t total_seconds;
    int64_t last_played;
    uint32_t play_count;
    bool favorite;
    uint64_t smart_score;
} random_candidate_t;

#define SMART_PLAYLIST_MAX_ROOTS 8

typedef enum {
    SMART_PLAYLIST_SORT_TITLE = 0,
    SMART_PLAYLIST_SORT_YEAR,
    SMART_PLAYLIST_SORT_PUBLISHER,
    SMART_PLAYLIST_SORT_RANDOM,
} smart_playlist_sort_t;

typedef struct {
    bool enabled;
    char roots[SMART_PLAYLIST_MAX_ROOTS][512];
    int root_count;
    char title_contains[96];
    char publisher_contains[96];
    char developer_contains[96];
    char genre_contains[64];
    char series_contains[64];
    char modes_contains[96];
    char description_contains[128];
    bool filter_year;
    int year_min;
    int year_max;
    bool filter_age;
    int age_min;
    int age_max;
    bool filter_players;
    int players_min;
    int players_max;
    bool filter_region;
    char region_code;
    smart_playlist_sort_t sort;
} smart_playlist_query_t;

/** ROM that matched a smart playlist, with what it is sorted by. */
typedef struct {
    char *path;
    char *sort_key;
    int year;
} smart_playlist_match_t;

#define SMART_SCAN_MAX_DEPTH 7
#define SMART_SCAN_SLICE_US 15000

/**
 * Search for a smart playlist, continued a slice per frame by view_browser_display.
 * It opens every ROM under the search roots, which takes seconds on a full card.
 */
typedef struct {
    path_t *playlist;
    uint64_t content_hash;
    smart_playlist_query_t query;
    int next_root;
    path_t *path;
    int depth;
    DIR dirs[SMART_SCAN_MAX_DEPTH];
    rom_info_t rom_info;
    smart_playlist_match_t *matches;
    int count;
    int capacity;
} smart_scan_t;

static smart_scan_t *smart_scan = NULL;

#define SMART_RESULTS_SLOTS 4
#define SMART_RESULTS_MAX_BYTES (256 * 1024)

/** Finished search. Kept until a folder is reloaded, because files may have changed then. */
typedef struct {
    char *playlist_path;
    uint64_t content_hash;
    char **paths;
    int count;
    size_t bytes;
    uint32_t last_used;
} smart_results_t;

static smart_results_t smart_results[SMART_RESULTS_SLOTS];
static uint32_t smart_results_tick = 0;

/** Contents of an M3U file. */
typedef struct {
    uint64_t content_hash;
    playlist_props_t props;
    smart_playlist_query_t query;
    char **paths;
    int count;
    int capacity;
} playlist_t;

static uint32_t fast_scroll_at = 0;     // When C▲ or C▼ moved the selection, 0 for never
static bool open_menu = false;          // Another tab wants the menu of the Start button

/** The random game is not selected at once: the list rolls on to it, slower and slower. */
static struct {
    int target;
    int steps;      // Rows left, 0 when it does not roll
    uint32_t next_at;
} roll;

static char *trim_line (char *line);
static void smart_scan_cancel(void);
static void smart_results_clear(void);
static int random_candidate_compare_underplayed(const void *a, const void *b);
static int random_candidate_compare_smart(const void *a, const void *b);
static char *browser_entry_path(menu_t *menu, int index);
static bool path_is_favorite(menu_t *menu, const char *path);
static int browser_pick_random_index(menu_t *menu);
static bool browser_picker_is_active(menu_t *menu);
static bool browser_is_picker_root(menu_t *menu);
static void browser_close_picker(menu_t *menu, menu_mode_t next_mode);
static bool browser_try_pick_menu_music_file(menu_t *menu);
static bool browser_try_pick_screensaver_logo_file(menu_t *menu);
static void browser_restore_playlist_overrides(menu_t *menu);
static void browser_apply_playlist_overrides(menu_t *menu, const playlist_props_t *props);
static void browser_apply_playlist_overrides_deferred(menu_t *menu);
typedef struct {
    bool active;
    bool theme_applied;
    bool bgm_applied;
    char *pending_bgm_path;
    bool text_panel_applied;
    char *pending_screensaver_logo_path;
    bool viz_style_applied;
    bool viz_intensity_applied;
    bool background_applied;
    bool background_loading;
    char *background_path;
    enum { BACKGROUND_IDLE, BACKGROUND_TRY_CACHE, BACKGROUND_TRY_DECODE } background_step;
    int deferred_heavy_frames;
} playlist_override_state_t;

static playlist_override_state_t playlist_override = {0};

static bool path_is_hidden (path_t *path) {
    char *stripped_path = strip_fs_prefix(path_get(path));

    // Check for hidden files based on full path
    for (size_t i = 0; hidden_root_paths[i] != NULL; i++) {
        if (strcmp(stripped_path, hidden_root_paths[i]) == 0) {
            return true;
        }
    }

    char *basename = file_basename(stripped_path);
    size_t basename_len = strlen(basename);

    // Check for hidden files based on filename
    for (size_t i = 0; i < HIDDEN_BASENAMES_COUNT; i++) {
        if (basename_len == hidden_basenames[i].len &&
            strncmp(basename, hidden_basenames[i].str, hidden_basenames[i].len) == 0) {
            return true;
        }
    }
    return false;
}

_Static_assert(__ENTRY_TYPE_COUNT == 14, "Update entry_type_sort_priority when adding entry types");
static const uint8_t entry_type_sort_priority[] = {
    [ENTRY_TYPE_DIR]       = 0,
    [ENTRY_TYPE_ARCHIVE]   = 1,
    [ENTRY_TYPE_DISK]      = 2,
    [ENTRY_TYPE_EMULATOR]  = 3,
    [ENTRY_TYPE_IMAGE]     = 4,
    [ENTRY_TYPE_MUSIC]     = 5,
    [ENTRY_TYPE_ROM]       = 6,
    [ENTRY_TYPE_ROM_CHEAT] = 7,
    [ENTRY_TYPE_ROM_PATCH] = 8,
    [ENTRY_TYPE_PLAYLIST]  = 9,
    [ENTRY_TYPE_SAVE]      = 10,
    [ENTRY_TYPE_TEXT]       = 11,
    [ENTRY_TYPE_OTHER]     = 12,
    [ENTRY_TYPE_ARCHIVED]  = 13,
};

static int compare_entry (const void *pa, const void *pb) {
    const entry_t *a = (const entry_t *) (pa);
    const entry_t *b = (const entry_t *) (pb);

    int pri_a = entry_type_sort_priority[a->type];
    int pri_b = entry_type_sort_priority[b->type];
    if (pri_a != pri_b) {
        return pri_a - pri_b;
    }

    return strcasecmp((const char *) (a->name), (const char *) (b->name));
}

static bool browser_picker_is_active(menu_t *menu) {
    return menu && menu->browser.picker != BROWSER_PICKER_NONE;
}

static bool browser_is_picker_root(menu_t *menu) {
    if (!browser_picker_is_active(menu) || !menu->browser.directory || !menu->browser.picker_root) {
        return false;
    }
    return path_are_match(menu->browser.directory, menu->browser.picker_root);
}

static void browser_close_picker(menu_t *menu, menu_mode_t next_mode) {
    if (!menu) {
        return;
    }

    menu->browser.picker = BROWSER_PICKER_NONE;
    menu->browser.picker_return_mode = MENU_MODE_BROWSER;
    if (menu->browser.picker_root) {
        path_free(menu->browser.picker_root);
        menu->browser.picker_root = NULL;
    }
    if (menu->browser.picker_return_file) {
        // view_browser_init goes back to where the player was.
        path_free(menu->browser.select_file);
        menu->browser.select_file = menu->browser.picker_return_file;
        menu->browser.picker_return_file = NULL;
    }
    menu->next_mode = next_mode;
}

void view_browser_pick (menu_t *menu, browser_picker_t picker, const char *directory) {
    path_t *root = path_init(menu->storage_prefix, (char *)directory);
    directory_create(path_get(root));

    if (!browser_picker_is_active(menu)) {
        path_free(menu->browser.picker_return_file);
        // After another picker, the browser was not back in its folder yet.
        menu->browser.picker_return_file = path_clone(menu->browser.select_file ? menu->browser.select_file : menu->browser.directory);
        if (!menu->browser.select_file && menu->browser.entry && !menu->browser.playlist && !menu->browser.archive) {
            path_push(menu->browser.picker_return_file, menu->browser.entry->name);
        }
    }
    path_free(menu->browser.select_file);
    menu->browser.select_file = NULL;
    path_free(menu->browser.picker_root);
    menu->browser.picker_root = path_clone(root);
    path_free(menu->browser.directory);
    menu->browser.directory = root;
    menu->browser.valid = false;
    menu->browser.reload = false;
    menu->browser.picker = picker;
    menu->browser.picker_return_mode = MENU_MODE_SETTINGS_EDITOR;
    menu->next_mode = MENU_MODE_BROWSER;
}

void view_browser_close_picker (menu_t *menu) {
    browser_close_picker(menu, menu->browser.picker_return_mode);
}

static bool browser_try_pick_menu_music_file(menu_t *menu) {
    if (!menu || menu->browser.picker != BROWSER_PICKER_MENU_BGM || !menu->browser.entry) {
        return false;
    }

    if (menu->browser.entry->type != ENTRY_TYPE_MUSIC) {
        if (menu->browser.entry->type != ENTRY_TYPE_DIR) {
            menu_show_error(menu, "Select an MP3 or WAV64 file");
        }
        return false;
    }

    char *entry_path = browser_entry_path(menu, menu->browser.selected);
    if (!entry_path) {
        menu_show_error(menu, "Failed to resolve file path");
        return true;
    }
    if (string_ends_with_ignore_case(entry_path, ".wav64") && wav64_file_check(entry_path) != MP3PLAYER_OK) {
        free(entry_path);
        menu_show_error(menu, "This song can't be played");
        return true;
    }
    if (menu->settings.bgm_file) {
        free(menu->settings.bgm_file);
    }
    menu->settings.bgm_file = strdup(strip_fs_prefix(entry_path));
    free(entry_path);
    menu->bgm_reload_requested = true;
    settings_save(&menu->settings);
    browser_close_picker(menu, MENU_MODE_SETTINGS_EDITOR);
    return true;
}

static bool browser_try_pick_screensaver_logo_file(menu_t *menu) {
    if (!menu || menu->browser.picker != BROWSER_PICKER_SCREENSAVER_LOGO || !menu->browser.entry) {
        return false;
    }

    if (menu->browser.entry->type != ENTRY_TYPE_IMAGE) {
        if (menu->browser.entry->type != ENTRY_TYPE_DIR) {
            menu_show_error(menu, "Select a PNG file");
        }
        return false;
    }

    char *entry_path = browser_entry_path(menu, menu->browser.selected);
    if (!entry_path) {
        menu_show_error(menu, "Failed to resolve file path");
        return true;
    }
    if (menu->settings.screensaver_logo_file) {
        free(menu->settings.screensaver_logo_file);
    }
    menu->settings.screensaver_logo_file = strdup(strip_fs_prefix(entry_path));
    free(entry_path);
    menu->screensaver_logo_reload_requested = true;
    settings_save(&menu->settings);
    browser_close_picker(menu, MENU_MODE_SETTINGS_EDITOR);
    return true;
}

static int compare_entry_reverse (const void *pa, const void *pb) {
    return compare_entry(pb, pa);
}

static int compare_entry_index (const void *pa, const void *pb) {
    return ((const entry_t *) (pa))->index - ((const entry_t *) (pb))->index;
}

static void browser_apply_sort (menu_t *menu) {
    if ((menu->browser.entries <= 1) || (menu->browser.list == NULL)) {
        return;
    }

    entry_t *selected_entry = menu->browser.entry;
    const char *selected_name = (selected_entry != NULL) ? selected_entry->name : NULL;
    const char *selected_path = (selected_entry != NULL) ? selected_entry->path : NULL;
    entry_type_t selected_type = (selected_entry != NULL) ? selected_entry->type : ENTRY_TYPE_OTHER;

    switch (menu->browser.sort_mode) {
        case BROWSER_SORT_AZ:
            qsort(menu->browser.list, menu->browser.entries, sizeof(entry_t), compare_entry);
            break;
        case BROWSER_SORT_ZA:
            qsort(menu->browser.list, menu->browser.entries, sizeof(entry_t), compare_entry_reverse);
            break;
        case BROWSER_SORT_CUSTOM:
        default:
            qsort(menu->browser.list, menu->browser.entries, sizeof(entry_t), compare_entry_index);
            break;
    }

    browser_grid_forget(menu->browser.list);

    if (selected_name == NULL) {
        return;
    }

    for (int32_t i = 0; i < menu->browser.entries; i++) {
        entry_t *entry = &menu->browser.list[i];
        if (entry->type != selected_type) {
            continue;
        }
        if (strcmp(entry->name, selected_name) != 0) {
            continue;
        }
        if (((entry->path == NULL) && (selected_path == NULL)) ||
            ((entry->path != NULL) && (selected_path != NULL) && strcmp(entry->path, selected_path) == 0)) {
            menu->browser.selected = i;
            menu->browser.entry = entry;
            return;
        }
    }

    if (menu->browser.selected >= menu->browser.entries) {
        menu->browser.selected = menu->browser.entries - 1;
    }
    if (menu->browser.selected < 0) {
        menu->browser.selected = 0;
    }
    menu->browser.entry = &menu->browser.list[menu->browser.selected];
}

static int random_candidate_compare_underplayed(const void *a, const void *b) {
    const random_candidate_t *lhs = (const random_candidate_t *)a;
    const random_candidate_t *rhs = (const random_candidate_t *)b;
    if (lhs->total_seconds < rhs->total_seconds) return -1;
    if (lhs->total_seconds > rhs->total_seconds) return 1;
    return lhs->index - rhs->index;
}

static int random_candidate_compare_smart(const void *a, const void *b) {
    const random_candidate_t *lhs = (const random_candidate_t *)a;
    const random_candidate_t *rhs = (const random_candidate_t *)b;
    if (lhs->smart_score < rhs->smart_score) return 1;
    if (lhs->smart_score > rhs->smart_score) return -1;
    if (lhs->total_seconds < rhs->total_seconds) return -1;
    if (lhs->total_seconds > rhs->total_seconds) return 1;
    return lhs->index - rhs->index;
}

static char *browser_entry_path(menu_t *menu, int index) {
    if (!menu || index < 0 || index >= menu->browser.entries) {
        return NULL;
    }

    entry_t *entry = &menu->browser.list[index];
    if (entry->path) {
        return strdup(entry->path);
    }
    if (!entry->name) {
        return NULL;
    }

    path_t *path = path_clone_push(menu->browser.directory, entry->name);
    if (!path) {
        return NULL;
    }

    char *resolved = strdup(path_get(path));
    path_free(path);
    return resolved;
}

static bool path_is_favorite(menu_t *menu, const char *path) {
    if (!menu || !path) {
        return false;
    }

    char game_id[ROM_STABLE_ID_LENGTH] = {0};
    rom_info_get_stable_id_for_path_cached(path, game_id, sizeof(game_id));

    for (int i = 0; i < FAVORITES_COUNT; i++) {
        bookkeeping_item_t *item = &menu->bookkeeping.favorite_items[i];
        if (item->bookkeeping_type == BOOKKEEPING_TYPE_EMPTY || item->primary_path == NULL) {
            continue;
        }
        if (strcmp(path_get(item->primary_path), path) == 0) {
            return true;
        }
        if (game_id[0] != '\0' &&
            item->game_id[0] != '\0' &&
            strcmp(item->game_id, game_id) == 0) {
            return true;
        }
    }
    return false;
}

static int browser_pick_random_index(menu_t *menu) {
    if (!menu || menu->browser.entries <= 0) {
        return -1;
    }

    int mode = menu->settings.browser_random_mode;
    if (mode < RANDOM_MODE_ANY_GAME || mode > RANDOM_MODE_SMART) {
        mode = RANDOM_MODE_ANY_GAME;
    }

    random_candidate_t *candidates = malloc((size_t)menu->browser.entries * sizeof(random_candidate_t));
    if (!candidates) {
        return -1;
    }

    int count = 0;
    for (int i = 0; i < menu->browser.entries; i++) {
        entry_t *entry = &menu->browser.list[i];
        if (!browser_entry_is_game(entry)) {
            continue;
        }

        char *entry_path = browser_entry_path(menu, i);
        if (!entry_path) {
            continue;
        }

        bool keep = false;
        uint64_t total_seconds = 0;
        int64_t last_played = 0;
        uint32_t play_count = 0;
        bool favorite = false;
        uint64_t smart_score = 0;

        if (mode == RANDOM_MODE_ANY_GAME) {
            keep = true;
        } else if (mode == RANDOM_MODE_UNPLAYED) {
            playtime_entry_t *stat = playtime_get_if_cached(&menu->playtime, entry_path);
            keep = (stat == NULL || stat->play_count == 0);
        } else if (mode == RANDOM_MODE_UNDERPLAYED) {
            playtime_entry_t *stat = playtime_get_if_cached(&menu->playtime, entry_path);
            total_seconds = stat ? stat->total_seconds : 0;
            keep = true;
        } else if (mode == RANDOM_MODE_FAVORITES) {
            keep = path_is_favorite(menu, entry_path);
        } else if (mode == RANDOM_MODE_SMART) {
            playtime_entry_t *stat = playtime_get_if_cached(&menu->playtime, entry_path);
            total_seconds = stat ? stat->total_seconds : 0;
            last_played = stat ? stat->last_played : 0;
            play_count = stat ? stat->play_count : 0;
            favorite = path_is_favorite(menu, entry_path);

            uint64_t age_days = 3650;
            if (last_played > 0 && menu->current_time > last_played) {
                age_days = (uint64_t)(menu->current_time - last_played) / 86400u;
                if (age_days > 3650) {
                    age_days = 3650;
                }
            }

            uint64_t total_hours = total_seconds / 3600u;
            if (total_hours > 500) {
                total_hours = 500;
            }
            uint64_t capped_play_count = play_count;
            if (capped_play_count > 200) {
                capped_play_count = 200;
            }

            smart_score += (play_count == 0) ? 1000000u : 0u;
            smart_score += age_days * 1000u;
            smart_score += favorite ? 250000u : 0u;
            smart_score += (500u - total_hours) * 100u;
            smart_score += (200u - capped_play_count) * 50u;
            keep = true;
        }

        if (keep) {
            candidates[count].index = i;
            candidates[count].total_seconds = total_seconds;
            candidates[count].last_played = last_played;
            candidates[count].play_count = play_count;
            candidates[count].favorite = favorite;
            candidates[count].smart_score = smart_score;
            count++;
        }

        free(entry_path);
    }

    if (count == 0 && mode != RANDOM_MODE_ANY_GAME) {
        menu->settings.browser_random_mode = RANDOM_MODE_ANY_GAME;
        settings_save(&menu->settings);
        free(candidates);
        return browser_pick_random_index(menu);
    }

    int next = -1;
    if (count > 0) {
        random_entry_state = (random_entry_state * 1664525u) + 1013904223u + (uint32_t)menu->browser.selected + (uint32_t)menu->browser.entries + (uint32_t)mode;

        if (mode == RANDOM_MODE_UNDERPLAYED || mode == RANDOM_MODE_SMART) {
            qsort(
                candidates,
                (size_t)count,
                sizeof(random_candidate_t),
                (mode == RANDOM_MODE_SMART) ? random_candidate_compare_smart : random_candidate_compare_underplayed
            );
            int pool = (mode == RANDOM_MODE_SMART) ? (count / 3) : (count / 4);
            if (pool < 1) {
                pool = 1;
            }
            next = candidates[(int)(random_entry_state % (uint32_t)pool)].index;
        } else {
            next = candidates[(int)(random_entry_state % (uint32_t)count)].index;
        }

        if (next == menu->browser.selected && count > 1) {
            for (int i = 0; i < count; i++) {
                if (candidates[i].index != menu->browser.selected) {
                    next = candidates[i].index;
                    break;
                }
            }
        }
    }

    free(candidates);
    return next;
}

static browser_screen_t browser_get_screen (menu_t *menu) {
    return (browser_screen_t) {
        .list = menu->browser.list,
        .entries = menu->browser.entries,
        .selected = menu->browser.selected,
        .sort_mode = menu->browser.sort_mode,
    };
}

static void browser_list_reset (menu_t *menu) {
    if (menu->browser.archive) {
        mz_zip_reader_end(&menu->browser.zip);
    }
    menu->browser.archive = false;
    menu->browser.playlist = false;

    menu->browser.list = NULL;
    menu->browser.entries = 0;
    menu->browser.entry = NULL;
    menu->browser.selected = -1;
    browser_search_close();
    roll.steps = 0;
    fast_scroll_at = 0;
}

static void browser_list_free (menu_t *menu) {
    browser_screen_t screen = browser_get_screen(menu);
    browser_screen_free(&screen);
    browser_list_reset(menu);
}

/** Put the list of a folder aside for browser_list_restore. Playlists and archives are freed. */
static void browser_list_leave (menu_t *menu, path_t *directory) {
    if (menu->browser.playlist || menu->browser.archive || menu->browser.entries == 0) {
        browser_list_free(menu);
        return;
    }
    browser_history_put(path_get(directory), browser_get_screen(menu));
    browser_list_reset(menu);
}

/** Show the current directory without reading the card. Returns false if its list was not kept. */
static bool browser_list_restore (menu_t *menu) {
    browser_screen_t screen;
    if (!browser_history_take(path_get(menu->browser.directory), &screen)) {
        return false;
    }
    browser_list_free(menu);
    menu->browser.list = screen.list;
    menu->browser.entries = screen.entries;
    menu->browser.selected = screen.selected;
    menu->browser.entry = &screen.list[screen.selected];
    if (screen.sort_mode != menu->browser.sort_mode) {
        browser_apply_sort(menu);
    }
    return true;
}

void view_browser_deinit (menu_t *menu) {
    if (!menu) {
        return;
    }
    browser_list_free(menu);
    browser_history_clear();
    smart_scan_cancel();
    smart_results_clear();
}

static bool load_archive (menu_t *menu) {
    browser_list_free(menu);

    mz_zip_zero_struct(&menu->browser.zip);
    if (!mz_zip_reader_init_file(&menu->browser.zip, path_get(menu->browser.directory), 0)) {
        return true;
    }

    menu->browser.archive = true;
    mz_uint file_count = mz_zip_reader_get_num_files(&menu->browser.zip);
    if (file_count > BROWSER_MAX_ENTRIES) {
        browser_list_free(menu);
        return true;
    }
    menu->browser.list = calloc(file_count + 1, sizeof(entry_t));
    if (!menu->browser.list) {
        browser_list_free(menu);
        return true;
    }

    // Count entries as they are filled, browser_list_free frees that many.
    for (int32_t i = 0; i < (int32_t)file_count; i++) {
        entry_t *entry = &menu->browser.list[i];

        mz_zip_archive_file_stat info;
        if (!mz_zip_reader_file_stat(&menu->browser.zip, i, &info)) {
            browser_list_free(menu);
            return true;
        }

        entry->name = strdup(info.m_filename);
        if (!entry->name) {
            browser_list_free(menu);
            return true;
        }
        entry->path = NULL;

        entry->type = ENTRY_TYPE_ARCHIVED;
        entry->size = info.m_uncomp_size;
        entry->index = i;
        menu->browser.entries++;
    }

    browser_apply_sort(menu);

    if (menu->browser.entries > 0) {
        menu->browser.selected = 0;
        menu->browser.entry = &menu->browser.list[menu->browser.selected];
    }

    return false;
}

static char *trim_line (char *line) {
    if (line == NULL) {
        return NULL;
    }

    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t')) {
        line[len - 1] = '\0';
        len--;
    }

    while (*line == ' ' || *line == '\t') {
        line++;
    }

    return line;
}

static void playlist_background_callback (png_err_t err, surface_t *decoded_image, void *callback_data) {
    (void)callback_data;
    playlist_override.background_loading = false;

    if (err != PNG_OK) {
        return;
    }

    if (!playlist_override.active) {
        surface_free(decoded_image);
        free(decoded_image);
        return;
    }

    ui_components_background_replace_image_temporary(decoded_image);
    ui_components_background_save_temporary_cache(playlist_override.background_path);
    playlist_override.background_applied = true;
}

void browser_playlist_perf_note_screensaver_logo_reload(uint32_t ms) {
    debugf("Playlist perf: screensaver logo reload=%lums\n", (unsigned long)ms);
}

static int playlist_theme_id_from_string(const char *value) {
    if (!value || !value[0]) {
        return -1;
    }

    char *end = NULL;
    long parsed = strtol(value, &end, 10);
    if (end && *end == '\0') {
        if (parsed >= 0 && parsed < ui_components_theme_count()) {
            return (int)parsed;
        }
    }

    for (int i = 0; i < ui_components_theme_count(); i++) {
        if (strcasecmp(value, ui_components_theme_name(i)) == 0) {
            return i;
        }
    }
    return -1;
}

static char *playlist_resolve_path(menu_t *menu, path_t *playlist_dir, const char *raw_path) {
    return path_resolve(menu->storage_prefix, path_get(playlist_dir), raw_path);
}

static void smart_playlist_query_init(smart_playlist_query_t *query) {
    if (!query) {
        return;
    }
    memset(query, 0, sizeof(*query));
    query->sort = SMART_PLAYLIST_SORT_TITLE;
}

static bool smart_playlist_add_root(smart_playlist_query_t *query, const char *root_path) {
    if (!query || !root_path || !root_path[0] || query->root_count >= SMART_PLAYLIST_MAX_ROOTS) {
        return false;
    }
    for (int i = 0; i < query->root_count; i++) {
        if (strcmp(query->roots[i], root_path) == 0) {
            return true;
        }
    }
    snprintf(query->roots[query->root_count], sizeof(query->roots[query->root_count]), "%s", root_path);
    query->root_count++;
    query->enabled = true;
    return true;
}

static bool string_contains_ignore_case(const char *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) {
        return false;
    }
    size_t needle_len = strlen(needle);
    size_t haystack_len = strlen(haystack);
    if (needle_len > haystack_len) {
        return false;
    }

    for (size_t i = 0; i + needle_len <= haystack_len; i++) {
        bool match = true;
        for (size_t j = 0; j < needle_len; j++) {
            char a = haystack[i + j];
            char b = needle[j];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

static bool smart_playlist_parse_range(const char *value, int *out_min, int *out_max) {
    if (!value || !value[0] || !out_min || !out_max) {
        return false;
    }

    if (strncmp(value, ">=", 2) == 0) {
        *out_min = atoi(value + 2);
        *out_max = 9999;
        return true;
    }
    if (strncmp(value, "<=", 2) == 0) {
        *out_min = -9999;
        *out_max = atoi(value + 2);
        return true;
    }

    const char *dash = strchr(value, '-');
    if (dash && dash != value) {
        char left[32];
        size_t left_len = (size_t)(dash - value);
        if (left_len >= sizeof(left)) {
            left_len = sizeof(left) - 1;
        }
        memcpy(left, value, left_len);
        left[left_len] = '\0';
        *out_min = atoi(left);
        *out_max = atoi(dash + 1);
        return true;
    }

    *out_min = atoi(value);
    *out_max = *out_min;
    return true;
}

static bool smart_playlist_ranges_overlap(int lhs_min, int lhs_max, int rhs_min, int rhs_max) {
    return (lhs_min <= rhs_max) && (rhs_min <= lhs_max);
}

static bool smart_playlist_parse_region(const char *value, char *out_region) {
    if (!value || !value[0] || !out_region) {
        return false;
    }

    if (value[1] == '\0') {
        char c = value[0];
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        *out_region = c;
        return true;
    }

    if (strcasecmp(value, "USA") == 0 || strcasecmp(value, "US") == 0 || strcasecmp(value, "NTSC") == 0) {
        *out_region = 'E';
        return true;
    }
    if (strcasecmp(value, "PAL") == 0 || strcasecmp(value, "EUR") == 0 || strcasecmp(value, "EUROPE") == 0) {
        *out_region = 'P';
        return true;
    }
    if (strcasecmp(value, "JPN") == 0 || strcasecmp(value, "JP") == 0 || strcasecmp(value, "JAPAN") == 0) {
        *out_region = 'J';
        return true;
    }
    if (strcasecmp(value, "AUS") == 0 || strcasecmp(value, "AUSTRALIA") == 0) {
        *out_region = 'U';
        return true;
    }

    return false;
}

static smart_playlist_sort_t smart_playlist_parse_sort(const char *value) {
    if (!value || !value[0]) {
        return SMART_PLAYLIST_SORT_TITLE;
    }
    if (strcasecmp(value, "YEAR") == 0) {
        return SMART_PLAYLIST_SORT_YEAR;
    }
    if (strcasecmp(value, "PUBLISHER") == 0 || strcasecmp(value, "AUTHOR") == 0 || strcasecmp(value, "STUDIO") == 0) {
        return SMART_PLAYLIST_SORT_PUBLISHER;
    }
    if (strcasecmp(value, "RANDOM") == 0 || strcasecmp(value, "SHUFFLE") == 0) {
        return SMART_PLAYLIST_SORT_RANDOM;
    }
    return SMART_PLAYLIST_SORT_TITLE;
}

static bool smart_playlist_should_scan_dir(const char *dirname) {
    if (!dirname || !dirname[0]) {
        return false;
    }
    if (strcmp(dirname, ".") == 0 || strcmp(dirname, "..") == 0) {
        return false;
    }
    if (dirname[0] == '.') {
        return false;
    }
    if (strcmp(dirname, "menu") == 0 || strcmp(dirname, "ED64") == 0 || strcmp(dirname, "ED64P") == 0 ||
        strcmp(dirname, "System Volume Information") == 0) {
        return false;
    }
    return true;
}

static void smart_playlist_title_from_rom_info(const rom_info_t *rom_info, char *out, size_t out_len) {
    if (!out || out_len == 0) {
        return;
    }
    out[0] = '\0';
    if (!rom_info) {
        return;
    }
    if (rom_info->metadata.name[0] != '\0') {
        snprintf(out, out_len, "%s", rom_info->metadata.name);
        return;
    }

    size_t len = 0;
    while (len < sizeof(rom_info->title) && rom_info->title[len] != '\0') {
        len++;
    }
    while (len > 0 && rom_info->title[len - 1] == ' ') {
        len--;
    }
    if (len >= out_len) {
        len = out_len - 1;
    }
    memcpy(out, rom_info->title, len);
    out[len] = '\0';
}

static bool smart_playlist_matches(const smart_playlist_query_t *query, const rom_info_t *rom_info) {
    char title[ROM_METADATA_NAME_LENGTH];
    smart_playlist_title_from_rom_info(rom_info, title, sizeof(title));
    const char *publisher = rom_info->metadata.author;
    const char *developer = rom_info->metadata.developer;
    const char *genre = rom_info->metadata.genre;
    const char *series = rom_info->metadata.series;
    const char *modes = rom_info->metadata.modes;

    if (query->title_contains[0] != '\0') {
        if (title[0] == '\0' || !string_contains_ignore_case(title, query->title_contains)) {
            return false;
        }
    }
    if (query->publisher_contains[0] != '\0') {
        if (publisher[0] == '\0' || !string_contains_ignore_case(publisher, query->publisher_contains)) {
            return false;
        }
    }
    if (query->developer_contains[0] != '\0') {
        if (developer[0] == '\0' || !string_contains_ignore_case(developer, query->developer_contains)) {
            return false;
        }
    }
    if (query->genre_contains[0] != '\0') {
        if (genre[0] == '\0' || !string_contains_ignore_case(genre, query->genre_contains)) {
            return false;
        }
    }
    if (query->series_contains[0] != '\0') {
        if (series[0] == '\0' || !string_contains_ignore_case(series, query->series_contains)) {
            return false;
        }
    }
    if (query->modes_contains[0] != '\0') {
        if (modes[0] == '\0' || !string_contains_ignore_case(modes, query->modes_contains)) {
            return false;
        }
    }
    if (query->description_contains[0] != '\0') {
        bool short_match = rom_info->metadata.short_desc[0] != '\0' &&
                           string_contains_ignore_case(rom_info->metadata.short_desc, query->description_contains);
        bool long_match = rom_info->metadata.long_desc[0] != '\0' &&
                          string_contains_ignore_case(rom_info->metadata.long_desc, query->description_contains);
        if (!short_match && !long_match) {
            return false;
        }
    }
    if (query->filter_year) {
        if (rom_info->metadata.release_year < query->year_min || rom_info->metadata.release_year > query->year_max) {
            return false;
        }
    }
    if (query->filter_age) {
        if (rom_info->metadata.age_rating < query->age_min || rom_info->metadata.age_rating > query->age_max) {
            return false;
        }
    }
    if (query->filter_players) {
        int players_min = rom_info->metadata.players_min;
        int players_max = rom_info->metadata.players_max;
        if ((players_min < 0) && (players_max < 0)) {
            return false;
        }
        if (players_min < 0) {
            players_min = players_max;
        }
        if (players_max < 0) {
            players_max = players_min;
        }
        if (!smart_playlist_ranges_overlap(players_min, players_max, query->players_min, query->players_max)) {
            return false;
        }
    }
    if (query->filter_region) {
        char rom_region = rom_info->game_code[3];
        if (rom_region >= 'a' && rom_region <= 'z') {
            rom_region = (char)(rom_region - 'a' + 'A');
        }
        if (rom_region != query->region_code) {
            return false;
        }
    }

    return true;
}

static bool smart_playlist_query_needs_long_description(const smart_playlist_query_t *query) {
    return query && query->description_contains[0] != '\0';
}

static int smart_playlist_compare_path(const void *a, const void *b) {
    return strcmp(((const smart_playlist_match_t *)a)->path, ((const smart_playlist_match_t *)b)->path);
}

static int smart_playlist_compare_key(const void *a, const void *b) {
    const smart_playlist_match_t *lhs = (const smart_playlist_match_t *)a;
    const smart_playlist_match_t *rhs = (const smart_playlist_match_t *)b;
    if (lhs->year != rhs->year) {
        return (lhs->year < rhs->year) ? -1 : 1;
    }
    int cmp = strcasecmp(lhs->sort_key, rhs->sort_key);
    return (cmp != 0) ? cmp : strcmp(lhs->path, rhs->path);
}

static void smart_playlist_match_free(smart_playlist_match_t *match) {
    free(match->path);
    free(match->sort_key);
}

static bool smart_playlist_match_init(
    smart_playlist_match_t *match, const smart_playlist_query_t *query, const char *path, const rom_info_t *rom_info
) {
    char title[ROM_METADATA_NAME_LENGTH];
    smart_playlist_title_from_rom_info(rom_info, title, sizeof(title));

    char key[ROM_METADATA_AUTHOR_LENGTH + ROM_METADATA_NAME_LENGTH + 1];
    if (query->sort == SMART_PLAYLIST_SORT_PUBLISHER) {
        // \x01 sorts before any printable character, so a shorter publisher name comes first.
        snprintf(key, sizeof(key), "%s\x01%s", rom_info->metadata.author, title);
    } else {
        snprintf(key, sizeof(key), "%s", title);
    }

    match->path = strdup(path);
    match->sort_key = strdup(key);
    match->year = (query->sort == SMART_PLAYLIST_SORT_YEAR) ? rom_info->metadata.release_year : 0;
    if (!match->path || !match->sort_key) {
        smart_playlist_match_free(match);
        return false;
    }
    return true;
}

static void smart_results_free(smart_results_t *results) {
    for (int i = 0; i < results->count; i++) {
        free(results->paths[i]);
    }
    free(results->paths);
    free(results->playlist_path);
    memset(results, 0, sizeof(*results));
}

static void smart_results_clear(void) {
    for (int i = 0; i < SMART_RESULTS_SLOTS; i++) {
        smart_results_free(&smart_results[i]);
    }
}

static smart_results_t *smart_results_find(const char *playlist_path, uint64_t content_hash) {
    for (int i = 0; i < SMART_RESULTS_SLOTS; i++) {
        smart_results_t *results = &smart_results[i];
        if (results->playlist_path && results->content_hash == content_hash &&
            strcmp(results->playlist_path, playlist_path) == 0) {
            results->last_used = ++smart_results_tick;
            return results;
        }
    }
    return NULL;
}

/** Store a search result, dropping the least recently used ones to stay in budget. */
static void smart_results_add(smart_results_t added) {
    added.last_used = ++smart_results_tick;
    while (true) {
        size_t total = added.bytes;
        smart_results_t *slot = NULL;
        smart_results_t *oldest = NULL;
        for (int i = 0; i < SMART_RESULTS_SLOTS; i++) {
            smart_results_t *results = &smart_results[i];
            if (!results->playlist_path) {
                slot = results;
                continue;
            }
            total += results->bytes;
            if (!oldest || results->last_used < oldest->last_used) {
                oldest = results;
            }
        }
        // The new one always stays, whatever its size: opening the playlist needs it.
        if (slot && (total <= SMART_RESULTS_MAX_BYTES || !oldest)) {
            *slot = added;
            return;
        }
        smart_results_free(oldest);
    }
}

static bool browser_reserve_entry_capacity(menu_t *menu, int *capacity, int extra_entries) {
    if (!menu || !capacity || extra_entries <= 0) {
        return false;
    }

    int needed = menu->browser.entries + extra_entries;
    if (needed < 0 || needed > BROWSER_MAX_ENTRIES) {
        return false;
    }
    if (*capacity >= needed) {
        return true;
    }

    int next_capacity = (*capacity > 0) ? *capacity : 16;
    while (next_capacity < needed) {
        next_capacity *= 2;
        if (next_capacity > BROWSER_MAX_ENTRIES) {
            return false;
        }
    }

    entry_t *next = realloc(menu->browser.list, (size_t)next_capacity * sizeof(entry_t));
    if (!next) {
        return false;
    }

    menu->browser.list = next;
    *capacity = next_capacity;
    return true;
}

/** If a list of this length can grow by more_entries. Looks only now and then, and short lists always can. */
static bool browser_has_memory(int entries, int more_entries) {
    if (entries == 0 || entries % MEMORY_CHECK_ENTRIES != 0) {
        return true;
    }
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    return heap.free >= (int)(MEMORY_RESERVE + more_entries * (sizeof(entry_t) + 64));
}

/** Append a ROM to the list. Takes ownership of path, also on failure. */
static bool browser_append_rom(menu_t *menu, char *path, int *capacity) {
    char *name = (path && browser_has_memory(menu->browser.entries, 0)) ? strdup(file_basename(path)) : NULL;
    if (!name || !browser_reserve_entry_capacity(menu, capacity, 1)) {
        free(name);
        free(path);
        return false;
    }

    menu->browser.list[menu->browser.entries] = (entry_t) {
        .name = name,
        .path = path,
        .type = ENTRY_TYPE_ROM,
        .size = -1,
        .index = menu->browser.entries,
    };
    menu->browser.entries++;
    return true;
}

static bool playlist_prepend_text_entry(menu_t *menu, const char *entry_path, int *capacity) {
    if (!menu || !entry_path || !entry_path[0]) {
        return false;
    }

    if (!browser_reserve_entry_capacity(menu, capacity, 1)) {
        return false;
    }

    if (menu->browser.entries > 0) {
        memmove(&menu->browser.list[1], &menu->browser.list[0], (size_t)menu->browser.entries * sizeof(entry_t));
    }

    menu->browser.entries++;
    entry_t *entry = &menu->browser.list[0];
    memset(entry, 0, sizeof(*entry));
    entry->name = strdup(file_basename((char *)entry_path));
    entry->path = strdup(entry_path);
    entry->type = ENTRY_TYPE_TEXT;
    entry->size = -1;

    if (!entry->name || !entry->path) {
        free(entry->name);
        free(entry->path);
        if (menu->browser.entries > 1) {
            memmove(&menu->browser.list[0], &menu->browser.list[1], (size_t)(menu->browser.entries - 1) * sizeof(entry_t));
        }
        menu->browser.entries--;
        return false;
    }

    for (int i = 0; i < menu->browser.entries; i++) {
        menu->browser.list[i].index = i;
    }
    return true;
}

static char *playlist_find_context_text_path(path_t *playlist_path) {
    if (!playlist_path) {
        return NULL;
    }

    path_t *dir = path_clone(playlist_path);
    if (!dir) {
        return NULL;
    }

    const char *playlist_full_path = path_get(playlist_path);
    char *playlist_name = file_basename((char *)playlist_full_path);
    if (!playlist_name || !playlist_name[0]) {
        path_free(dir);
        return NULL;
    }

    char stem[256];
    snprintf(stem, sizeof(stem), "%s", playlist_name);
    char *dot = strrchr(stem, '.');
    if (dot) {
        *dot = '\0';
    }
    if (!stem[0]) {
        path_free(dir);
        return NULL;
    }

    char context_name[300];
    snprintf(context_name, sizeof(context_name), "_%s.txt", stem);

    path_pop(dir);
    path_push(dir, context_name);

    char *found = file_exists(path_get(dir)) ? strdup(path_get(dir)) : NULL;
    path_free(dir);
    return found;
}

static void smart_scan_cancel(void) {
    if (!smart_scan) {
        return;
    }
    while (smart_scan->depth > 0) {
        f_closedir(&smart_scan->dirs[--smart_scan->depth]);
    }
    for (int i = 0; i < smart_scan->count; i++) {
        smart_playlist_match_free(&smart_scan->matches[i]);
    }
    free(smart_scan->matches);
    path_free(smart_scan->path);
    path_free(smart_scan->playlist);
    free(smart_scan);
    smart_scan = NULL;
}

static bool smart_scan_start(menu_t *menu, const smart_playlist_query_t *query, uint64_t content_hash) {
    smart_scan_cancel();
    smart_scan = calloc(1, sizeof(*smart_scan));
    if (!smart_scan) {
        return false;
    }
    smart_scan->playlist = path_clone(menu->browser.directory);
    smart_scan->content_hash = content_hash;
    smart_scan->query = *query;
    if (smart_scan->query.root_count == 0) {
        smart_playlist_add_root(&smart_scan->query, menu->storage_prefix);
    }
    return true;
}

/** Returns false if the card can't be read. A folder that doesn't exist is skipped. */
static bool smart_scan_enter_dir(void) {
    FRESULT result = FR_NO_PATH;
    if (smart_scan->depth < SMART_SCAN_MAX_DEPTH) {
        result = f_opendir(&smart_scan->dirs[smart_scan->depth], strip_fs_prefix(path_get(smart_scan->path)));
    }
    if (result == FR_OK) {
        smart_scan->depth++;
    } else if (smart_scan->depth > 0) {
        path_pop(smart_scan->path);
    }
    return result == FR_OK || result == FR_NO_PATH || result == FR_NO_FILE || result == FR_INVALID_NAME;
}

/** Check the ROM at the current path. Returns false when out of memory. */
static bool smart_scan_check_rom(void) {
    rom_load_options_t options = {
        .include_config = false,
        .include_long_description = smart_playlist_query_needs_long_description(&smart_scan->query),
    };
    memset(&smart_scan->rom_info, 0, sizeof(smart_scan->rom_info));
    if (rom_config_load_ex(smart_scan->path, &smart_scan->rom_info, &options) != ROM_OK ||
        !smart_playlist_matches(&smart_scan->query, &smart_scan->rom_info) ||
        smart_scan->count >= BROWSER_MAX_ENTRIES) {
        return true;
    }

    if (smart_scan->count == smart_scan->capacity) {
        int capacity = smart_scan->capacity ? smart_scan->capacity * 2 : 32;
        smart_playlist_match_t *matches = realloc(smart_scan->matches, (size_t)capacity * sizeof(*matches));
        if (!matches) {
            return false;
        }
        smart_scan->matches = matches;
        smart_scan->capacity = capacity;
    }
    if (!smart_playlist_match_init(
            &smart_scan->matches[smart_scan->count], &smart_scan->query, path_get(smart_scan->path), &smart_scan->rom_info)) {
        return false;
    }
    smart_scan->count++;
    return true;
}

typedef enum { SMART_SCAN_RUNNING, SMART_SCAN_DONE, SMART_SCAN_NO_MEMORY, SMART_SCAN_READ_ERROR } smart_scan_status_t;

/** Look at one folder entry. */
static smart_scan_status_t smart_scan_step(void) {
    if (smart_scan->depth == 0) {
        if (smart_scan->next_root >= smart_scan->query.root_count) {
            return SMART_SCAN_DONE;
        }
        path_free(smart_scan->path);
        smart_scan->path = path_create(smart_scan->query.roots[smart_scan->next_root++]);
        return smart_scan_enter_dir() ? SMART_SCAN_RUNNING : SMART_SCAN_READ_ERROR;
    }

    FILINFO info;
    DIR *dir = &smart_scan->dirs[smart_scan->depth - 1];
    if (f_readdir(dir, &info) != FR_OK) {
        return SMART_SCAN_READ_ERROR;
    }
    if (info.fname[0] == '\0') {
        f_closedir(dir);
        if (--smart_scan->depth > 0) {
            path_pop(smart_scan->path);
        }
    } else if (info.fattrib & AM_DIR) {
        if (smart_playlist_should_scan_dir(info.fname)) {
            path_push(smart_scan->path, info.fname);
            return smart_scan_enter_dir() ? SMART_SCAN_RUNNING : SMART_SCAN_READ_ERROR;
        }
    } else if (file_has_extensions(info.fname, n64_rom_extensions) && !is_macos_leftover(info.fname)) {
        path_push(smart_scan->path, info.fname);
        bool ok = smart_scan_check_rom();
        path_pop(smart_scan->path);
        return ok ? SMART_SCAN_RUNNING : SMART_SCAN_NO_MEMORY;
    }
    return SMART_SCAN_RUNNING;
}

/** Sort the matches, drop the ones found under two roots and hand them to the results cache. */
static bool smart_scan_store_results(void) {
    smart_results_t results = {
        .playlist_path = strdup(path_get(smart_scan->playlist)),
        .content_hash = smart_scan->content_hash,
        .paths = malloc(((size_t)smart_scan->count + 1) * sizeof(char *)),
    };
    if (!results.playlist_path || !results.paths) {
        free(results.playlist_path);
        free(results.paths);
        return false;
    }

    smart_playlist_match_t *matches = smart_scan->matches;
    int unique = 0;
    if (smart_scan->count > 0) {
        qsort(matches, (size_t)smart_scan->count, sizeof(*matches), smart_playlist_compare_path);
        for (int i = 0; i < smart_scan->count; i++) {
            if (unique > 0 && strcmp(matches[unique - 1].path, matches[i].path) == 0) {
                smart_playlist_match_free(&matches[i]);
            } else {
                matches[unique++] = matches[i];
            }
        }
        qsort(matches, (size_t)unique, sizeof(*matches), smart_playlist_compare_key);
    }

    for (int i = 0; i < unique; i++) {
        results.paths[i] = matches[i].path;
        results.bytes += strlen(matches[i].path) + 1 + sizeof(char *);
        free(matches[i].sort_key);
    }
    results.count = unique;
    smart_scan->count = 0;
    smart_results_add(results);
    return true;
}

static void playlist_parse_directive(menu_t *menu, path_t *playlist_dir, const char *line, playlist_props_t *props, smart_playlist_query_t *smart_query) {
    if (!line || line[0] != '#') {
        return;
    }

    const char *prefix = "#SC64_";
    if (strncasecmp(line, prefix, strlen(prefix)) != 0) {
        return;
    }

    const char *body = line + strlen(prefix);
    const char *sep = strchr(body, '=');
    if (!sep) {
        return;
    }

    size_t key_len = (size_t)(sep - body);
    if (key_len == 0) {
        return;
    }

    char key[32];
    if (key_len >= sizeof(key)) {
        key_len = sizeof(key) - 1;
    }
    memcpy(key, body, key_len);
    key[key_len] = '\0';

    char value_buf[1024];
    snprintf(value_buf, sizeof(value_buf), "%s", sep + 1);
    char *value = trim_line(value_buf);
    if (!value || !value[0]) {
        return;
    }

    if (strcasecmp(key, "THEME") == 0) {
        free(props->theme);
        props->theme = strdup(value);
        return;
    }

    if (strcasecmp(key, "BGM") == 0 || strcasecmp(key, "MUSIC") == 0) {
        char *resolved = playlist_resolve_path(menu, playlist_dir, value);
        if (resolved) {
            free(props->bgm);
            props->bgm = resolved;
        }
        return;
    }

    if (strcasecmp(key, "BACKGROUND") == 0 || strcasecmp(key, "BG") == 0) {
        char *resolved = playlist_resolve_path(menu, playlist_dir, value);
        if (resolved) {
            free(props->bg);
            props->bg = resolved;
        }
        return;
    }

    if (strcasecmp(key, "TEXT_PANEL") == 0 || strcasecmp(key, "TEXT_OVERLAY") == 0) {
        if (strcasecmp(value, "ON") == 0 || strcasecmp(value, "TRUE") == 0 || strcmp(value, "1") == 0) {
            props->text_panel_enabled = 1;
        } else if (strcasecmp(value, "OFF") == 0 || strcasecmp(value, "FALSE") == 0 || strcmp(value, "0") == 0) {
            props->text_panel_enabled = 0;
        }
        return;
    }

    if (strcasecmp(key, "TEXT_PANEL_ALPHA") == 0 || strcasecmp(key, "TEXT_ALPHA") == 0) {
        char *end = NULL;
        long parsed = strtol(value, &end, 10);
        if (end && *end == '\0') {
            if (parsed < 0) parsed = 0;
            if (parsed > 255) parsed = 255;
            props->text_panel_alpha = (int)parsed;
        }
        return;
    }

    if (strcasecmp(key, "SCREENSAVER_LOGO") == 0 || strcasecmp(key, "SAVER_LOGO") == 0) {
        char *resolved = playlist_resolve_path(menu, playlist_dir, value);
        if (resolved) {
            free(props->screensaver_logo);
            props->screensaver_logo = resolved;
        }
        return;
    }

    if (strcasecmp(key, "VIZ_STYLE") == 0 || strcasecmp(key, "VISUALIZER_STYLE") == 0) {
        if (strcasecmp(value, "BARS") == 0) props->viz_style = UI_BACKGROUND_VISUALIZER_BARS;
        else if (strcasecmp(value, "PULSE") == 0 || strcasecmp(value, "PULSE_WASH") == 0 || strcasecmp(value, "PULSEWASH") == 0) props->viz_style = UI_BACKGROUND_VISUALIZER_PULSE_WASH;
        else if (strcasecmp(value, "SUNBURST") == 0) props->viz_style = UI_BACKGROUND_VISUALIZER_SUNBURST;
        else if (strcasecmp(value, "SCOPE") == 0 || strcasecmp(value, "OSC") == 0 || strcasecmp(value, "OSCILLOSCOPE") == 0) props->viz_style = UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE;
        else {
            char *end = NULL;
            long parsed = strtol(value, &end, 10);
            if (end && *end == '\0' && parsed >= 0 && parsed <= UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE) {
                props->viz_style = (int)parsed;
            }
        }
        return;
    }

    if (strcasecmp(key, "VIZ_INTENSITY") == 0 || strcasecmp(key, "VISUALIZER_INTENSITY") == 0) {
        if (strcasecmp(value, "SUBTLE") == 0 || strcasecmp(value, "LOW") == 0) props->viz_intensity = 0;
        else if (strcasecmp(value, "NORMAL") == 0 || strcasecmp(value, "MEDIUM") == 0) props->viz_intensity = 1;
        else if (strcasecmp(value, "FULL") == 0 || strcasecmp(value, "HIGH") == 0) props->viz_intensity = 2;
        else {
            char *end = NULL;
            long parsed = strtol(value, &end, 10);
            if (end && *end == '\0' && parsed >= 0 && parsed <= 2) {
                props->viz_intensity = (int)parsed;
            }
        }
        return;
    }

    if (strcasecmp(key, "VIEW") == 0 || strcasecmp(key, "BROWSER_VIEW") == 0 || strcasecmp(key, "LAYOUT") == 0) {
        if (strcasecmp(value, "GRID") == 0 || strcasecmp(value, "BOXART") == 0) {
            props->grid_view = 1;
        } else if (strcasecmp(value, "LIST") == 0) {
            props->grid_view = 0;
        }
        return;
    }

    if (!smart_query) {
        return;
    }

    if (strcasecmp(key, "SMART_ROOT") == 0 || strcasecmp(key, "ROOT") == 0) {
        char *resolved = playlist_resolve_path(menu, playlist_dir, value);
        if (resolved) {
            smart_playlist_add_root(smart_query, resolved);
            free(resolved);
        }
        return;
    }

    if (strcasecmp(key, "FILTER_TITLE") == 0 || strcasecmp(key, "FILTER_NAME") == 0) {
        snprintf(smart_query->title_contains, sizeof(smart_query->title_contains), "%s", value);
        smart_query->enabled = true;
        return;
    }

    if (strcasecmp(key, "FILTER_PUBLISHER") == 0 || strcasecmp(key, "FILTER_AUTHOR") == 0) {
        snprintf(smart_query->publisher_contains, sizeof(smart_query->publisher_contains), "%s", value);
        smart_query->enabled = true;
        return;
    }

    if (strcasecmp(key, "FILTER_DEVELOPER") == 0 || strcasecmp(key, "FILTER_DEV") == 0 ||
        strcasecmp(key, "FILTER_STUDIO") == 0 || strcasecmp(key, "DEVELOPER") == 0) {
        snprintf(smart_query->developer_contains, sizeof(smart_query->developer_contains), "%s", value);
        smart_query->enabled = true;
        return;
    }

    if (strcasecmp(key, "FILTER_GENRE") == 0 || strcasecmp(key, "GENRE") == 0) {
        snprintf(smart_query->genre_contains, sizeof(smart_query->genre_contains), "%s", value);
        smart_query->enabled = true;
        return;
    }

    if (strcasecmp(key, "FILTER_SERIES") == 0 || strcasecmp(key, "SERIES") == 0 || strcasecmp(key, "FRANCHISE") == 0) {
        snprintf(smart_query->series_contains, sizeof(smart_query->series_contains), "%s", value);
        smart_query->enabled = true;
        return;
    }

    if (strcasecmp(key, "FILTER_MODES") == 0 || strcasecmp(key, "FILTER_MODE") == 0 || strcasecmp(key, "MODES") == 0) {
        snprintf(smart_query->modes_contains, sizeof(smart_query->modes_contains), "%s", value);
        smart_query->enabled = true;
        return;
    }

    if (strcasecmp(key, "FILTER_DESCRIPTION") == 0 || strcasecmp(key, "FILTER_DESC") == 0 || strcasecmp(key, "FILTER_BLURB") == 0) {
        snprintf(smart_query->description_contains, sizeof(smart_query->description_contains), "%s", value);
        smart_query->enabled = true;
        return;
    }

    if (strcasecmp(key, "FILTER_YEAR") == 0 || strcasecmp(key, "YEAR") == 0) {
        if (smart_playlist_parse_range(value, &smart_query->year_min, &smart_query->year_max)) {
            smart_query->filter_year = true;
            smart_query->enabled = true;
        }
        return;
    }

    if (strcasecmp(key, "FILTER_AGE") == 0 || strcasecmp(key, "AGE") == 0) {
        if (smart_playlist_parse_range(value, &smart_query->age_min, &smart_query->age_max)) {
            smart_query->filter_age = true;
            smart_query->enabled = true;
        }
        return;
    }

    if (strcasecmp(key, "FILTER_PLAYERS") == 0 || strcasecmp(key, "PLAYERS") == 0) {
        if (smart_playlist_parse_range(value, &smart_query->players_min, &smart_query->players_max)) {
            smart_query->filter_players = true;
            smart_query->enabled = true;
        }
        return;
    }

    if (strcasecmp(key, "FILTER_REGION") == 0 || strcasecmp(key, "REGION") == 0) {
        char region_code = '\0';
        if (smart_playlist_parse_region(value, &region_code)) {
            smart_query->filter_region = true;
            smart_query->region_code = region_code;
            smart_query->enabled = true;
        }
        return;
    }

    if (strcasecmp(key, "SMART_SORT") == 0 || strcasecmp(key, "SORT") == 0) {
        smart_query->sort = smart_playlist_parse_sort(value);
        smart_query->enabled = true;
        return;
    }
}

static void browser_restore_playlist_overrides(menu_t *menu) {
    if (!playlist_override.active) {
        return;
    }

    if (playlist_override.background_loading) {
        png_decoder_abort();
        playlist_override.background_loading = false;
    }
    if (playlist_override.background_applied) {
        ui_components_background_reload_cache();
    }
    if (playlist_override.theme_applied) {
        ui_components_set_theme(menu->settings.ui_theme);
    }
    if (playlist_override.bgm_applied) {
        free(menu->runtime_bgm_override_file);
        menu->runtime_bgm_override_file = NULL;
        menu->bgm_reload_requested = true;
    }
    if (playlist_override.text_panel_applied) {
        ui_components_set_text_panel(menu->settings.text_panel_enabled, menu->settings.text_panel_alpha);
    }
    if (menu->runtime_screensaver_logo_file) {
        free(menu->runtime_screensaver_logo_file);
        menu->runtime_screensaver_logo_file = NULL;
        menu->screensaver_logo_reload_requested = true;
    }
    if (playlist_override.viz_style_applied) {
        ui_components_background_set_visualizer_style(menu->settings.background_visualizer_style);
    }
    if (playlist_override.viz_intensity_applied) {
        ui_components_background_set_visualizer_intensity(menu->settings.background_visualizer_intensity);
    }
    browser_grid_set_playlist_mode(-1);

    free(playlist_override.background_path);
    free(playlist_override.pending_bgm_path);
    free(playlist_override.pending_screensaver_logo_path);
    memset(&playlist_override, 0, sizeof(playlist_override));
}

static void browser_apply_playlist_overrides(menu_t *menu, const playlist_props_t *props) {
    if (!menu || !props) {
        return;
    }

    int theme_id = playlist_theme_id_from_string(props->theme);
    bool want_theme = (theme_id >= 0);
    bool want_bgm = (props->bgm && props->bgm[0] != '\0');
    bool want_bg = (props->bg && props->bg[0] != '\0');
    bool want_viz_style = (props->viz_style >= 0 && props->viz_style <= UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE);
    bool want_viz_intensity = (props->viz_intensity >= 0 && props->viz_intensity <= 2);
    bool want_text_panel_enabled = (props->text_panel_enabled == 0 || props->text_panel_enabled == 1);
    bool want_text_panel_alpha = (props->text_panel_alpha >= 0 && props->text_panel_alpha <= 255);
    bool want_screensaver_logo = (props->screensaver_logo && props->screensaver_logo[0] != '\0');
    bool want_grid_view = (props->grid_view == 0 || props->grid_view == 1);
    if (!want_theme && !want_bgm && !want_bg && !want_viz_style && !want_viz_intensity && !want_text_panel_enabled && !want_text_panel_alpha && !want_screensaver_logo && !want_grid_view) {
        return;
    }

    playlist_override.active = true;

    if (want_theme) {
        ui_components_set_theme(theme_id);
        playlist_override.theme_applied = true;
    }

    if (want_bgm) {
        free(playlist_override.pending_bgm_path);
        playlist_override.pending_bgm_path = strdup(props->bgm);
    }
    if (want_text_panel_enabled || want_text_panel_alpha) {
        bool enabled = want_text_panel_enabled ? (props->text_panel_enabled != 0) : menu->settings.text_panel_enabled;
        uint8_t alpha = want_text_panel_alpha ? (uint8_t)props->text_panel_alpha : menu->settings.text_panel_alpha;
        ui_components_set_text_panel(enabled, alpha);
        playlist_override.text_panel_applied = true;
    }
    if (want_screensaver_logo) {
        free(playlist_override.pending_screensaver_logo_path);
        playlist_override.pending_screensaver_logo_path = strdup(strip_fs_prefix((char *)props->screensaver_logo));
    }

    if (want_viz_style) {
        ui_components_background_set_visualizer_style(props->viz_style);
        playlist_override.viz_style_applied = true;
    }
    if (want_viz_intensity) {
        ui_components_background_set_visualizer_intensity(props->viz_intensity);
        playlist_override.viz_intensity_applied = true;
    }
    if (want_grid_view) {
        browser_grid_set_playlist_mode(props->grid_view);
    }

    if (want_bg) {
        free(playlist_override.background_path);
        playlist_override.background_path = strdup(props->bg);
        playlist_override.background_step = playlist_override.background_path ? BACKGROUND_TRY_CACHE : BACKGROUND_IDLE;
    }

    if (playlist_override.pending_bgm_path || playlist_override.pending_screensaver_logo_path || playlist_override.background_path) {
        playlist_override.deferred_heavy_frames = 1;
    }
}

static void browser_apply_playlist_overrides_deferred(menu_t *menu) {
    if (!menu || !playlist_override.active) {
        return;
    }

    if (playlist_override.deferred_heavy_frames > 0) {
        playlist_override.deferred_heavy_frames--;
        return;
    }

    if (playlist_override.pending_bgm_path) {
        free(menu->runtime_bgm_override_file);
        menu->runtime_bgm_override_file = playlist_override.pending_bgm_path;
        playlist_override.pending_bgm_path = NULL;
        menu->bgm_reload_requested = true;
        playlist_override.bgm_applied = true;
        return;
    }

    if (playlist_override.background_step == BACKGROUND_TRY_CACHE) {
        if (ui_components_background_load_temporary_cached(playlist_override.background_path)) {
            playlist_override.background_applied = true;
            playlist_override.background_step = BACKGROUND_IDLE;
        } else {
            playlist_override.background_step = BACKGROUND_TRY_DECODE;
        }
        return;
    }

    // The decoder may still be busy with boxart, wait for it.
    if (playlist_override.background_step == BACKGROUND_TRY_DECODE && !png_decoder_is_busy()) {
        png_err_t err = png_decoder_start(playlist_override.background_path, 640, 480, playlist_background_callback, NULL);
        playlist_override.background_loading = (err == PNG_OK);
        // A missing or broken file will not get better, do not try it again every frame.
        playlist_override.background_step = BACKGROUND_IDLE;
        return;
    }

    if (playlist_override.pending_screensaver_logo_path) {
        char *logo = playlist_override.pending_screensaver_logo_path;
        playlist_override.pending_screensaver_logo_path = NULL;
        if (menu->settings.screensaver_logo_file && strcmp(menu->settings.screensaver_logo_file, logo) == 0) {
            free(logo);
            return;
        }
        free(menu->runtime_screensaver_logo_file);
        menu->runtime_screensaver_logo_file = logo;
        menu->screensaver_logo_reload_requested = true;
        return;
    }
}

static void playlist_free(playlist_t *playlist) {
    playlist_props_free(&playlist->props);
    for (int i = 0; i < playlist->count; i++) {
        free(playlist->paths[i]);
    }
    free(playlist->paths);
    memset(playlist, 0, sizeof(*playlist));
}

/** Read an M3U file. Returns NULL, or what went wrong. */
static char *playlist_read(menu_t *menu, const char *file, playlist_t *playlist) {
    *playlist = (playlist_t) { .props = PLAYLIST_PROPS_DEFAULT, .content_hash = FNV1A_64_OFFSET_BASIS };
    smart_playlist_query_init(&playlist->query);

    FILE *f = fopen(file, "rb");
    if (!f) {
        return "Couldn't open playlist";
    }
    setvbuf(f, NULL, _IOFBF, PLAYLIST_READ_BUFFER);
    struct stat st;
    char *error = (fstat(fileno(f), &st) != 0) ? "Couldn't open playlist"
        : (st.st_size > PLAYLIST_MAX_BYTES) ? "This playlist is too large" : NULL;

    path_t *playlist_dir = path_clone(menu->browser.directory);
    path_pop(playlist_dir);

    char buffer[PLAYLIST_MAX_LINE];
    bool first_line = true;
    uint64_t audio_us = get_ticks_us();
    while (!error && fgets(buffer, sizeof(buffer), f)) {
        browser_poll_audio(&audio_us);
        size_t length = strlen(buffer);
        playlist->content_hash = fnv1a64_buf_update(playlist->content_hash, buffer, length);
        if (length == sizeof(buffer) - 1 && buffer[length - 1] != '\n') {
            // No path is that long
            int c;
            do {
                c = fgetc(f);
            } while (c != '\n' && c != EOF);
            continue;
        }

        // Editors on Windows like to put a byte order mark first.
        bool has_mark = first_line && strncmp(buffer, "\xEF\xBB\xBF", 3) == 0;
        first_line = false;
        char *line = trim_line(buffer + (has_mark ? 3 : 0));
        if (line[0] == '#') {
            playlist_parse_directive(menu, playlist_dir, line, &playlist->props, &playlist->query);
            continue;
        }
        if (!file_has_extensions(line, n64_rom_extensions)) {
            continue;
        }

        // Leave room for the text entry that load_playlist puts on top.
        if (playlist->count == BROWSER_MAX_ENTRIES - 1) {
            error = "This playlist has too many games";
            break;
        }
        if (!browser_has_memory(playlist->count, playlist->count)) {
            error = PLAYLIST_NO_MEMORY;
            break;
        }
        char *path = playlist_resolve_path(menu, playlist_dir, line);
        if (!path) {
            continue;
        }
        if (playlist->count == playlist->capacity) {
            int capacity = playlist->capacity ? playlist->capacity * 2 : 32;
            char **paths = realloc(playlist->paths, (size_t)capacity * sizeof(char *));
            if (!paths) {
                free(path);
                error = PLAYLIST_NO_MEMORY;
                break;
            }
            playlist->paths = paths;
            playlist->capacity = capacity;
        }
        playlist->paths[playlist->count++] = path;
    }
    if (!error && ferror(f)) {
        error = "Couldn't read playlist";
    }

    path_free(playlist_dir);
    fclose(f);
    if (error) {
        playlist_free(playlist);
    }
    return error;
}

/** Add the matches of a smart playlist that the M3U does not list itself. */
static bool playlist_append_results(menu_t *menu, const playlist_t *playlist, smart_results_t *results, int *capacity) {
    if (playlist->query.sort == SMART_PLAYLIST_SORT_RANDOM) {
        for (int i = results->count - 1; i > 0; i--) {
            random_entry_state = (random_entry_state * 1664525u) + 1013904223u + (uint32_t)get_ticks();
            int j = (int)((random_entry_state >> 8) % (uint32_t)(i + 1));
            char *path = results->paths[i];
            results->paths[i] = results->paths[j];
            results->paths[j] = path;
        }
    }

    const int listed = menu->browser.entries;
    uint64_t audio_us = get_ticks_us();
    // Leave room for the text entry that load_playlist puts on top.
    for (int i = 0; i < results->count && menu->browser.entries < BROWSER_MAX_ENTRIES - 1; i++) {
        bool duplicate = false;
        for (int j = 0; j < listed && !duplicate; j++) {
            duplicate = (strcmp(menu->browser.list[j].path, results->paths[i]) == 0);
        }
        if (!duplicate && !browser_append_rom(menu, strdup(results->paths[i]), capacity)) {
            return false;
        }
        browser_poll_audio(&audio_us);
    }
    return true;
}

/**
 * Open the M3U file at menu->browser.directory. For a smart playlist without
 * results this only starts the search, and smart_scan is set on return.
 *
 * The current list stays in place unless the file was read and parsed.
 * Returns NULL, or what went wrong.
 */
static char *load_playlist (menu_t *menu, path_t *previous_directory) {
    [[maybe_unused]] uint64_t start_us = get_ticks_us();
    const char *playlist_path = path_get(menu->browser.directory);

    playlist_t playlist;
    char *error = playlist_read(menu, playlist_path, &playlist);
    if (error) {
        return error;
    }

    smart_results_t *results = NULL;
    if (playlist.query.enabled) {
        results = smart_results_find(playlist_path, playlist.content_hash);
        if (!results) {
            bool started = smart_scan_start(menu, &playlist.query, playlist.content_hash);
            playlist_free(&playlist);
            return started ? NULL : PLAYLIST_NO_MEMORY;
        }
    }

    browser_list_leave(menu, previous_directory);
    menu->browser.playlist = true;

    int capacity = 0;
    int count = playlist.count + (results ? results->count : 0) + 1;    // One for the text entry
    bool ok = browser_reserve_entry_capacity(menu, &capacity, count < BROWSER_MAX_ENTRIES ? count : BROWSER_MAX_ENTRIES);
    uint64_t audio_us = get_ticks_us();
    for (int i = 0; ok && i < playlist.count; i++) {
        ok = browser_append_rom(menu, playlist.paths[i], &capacity);
        playlist.paths[i] = NULL;
        browser_poll_audio(&audio_us);
    }
    ok = ok && (!results || playlist_append_results(menu, &playlist, results, &capacity));
    if (!ok) {
        playlist_free(&playlist);
        browser_list_free(menu);
        return PLAYLIST_NO_MEMORY;
    }

    char *context_path = playlist_find_context_text_path(menu->browser.directory);
    if (context_path) {
        playlist_prepend_text_entry(menu, context_path, &capacity);
        free(context_path);
    }

    if (menu->browser.entries > 0) {
        menu->browser.selected = 0;
        menu->browser.entry = &menu->browser.list[0];
    }

    // Playlists open in the order of the file.
    menu->browser.sort_mode = BROWSER_SORT_CUSTOM;
    browser_apply_playlist_overrides(menu, &playlist.props);
    playlist_free(&playlist);

    debugf("Playlist open: %lums, %ld entries, %s\n",
        (unsigned long)((get_ticks_us() - start_us) / 1000), (long)menu->browser.entries, playlist_path);
    return NULL;
}

static void close_playlist (menu_t *menu) {
    if (menu->browser.playlist) {
        // Playlists open in their own order, folders go back to the saved one.
        menu->browser.sort_mode = (browser_sort_t)menu->settings.browser_sort_mode;
    }
    if (menu->browser.playlist || playlist_override.active) {
        browser_restore_playlist_overrides(menu);
    }
}

static bool load_directory (menu_t *menu) {
    int result;
    dir_t info;
    int directory_capacity = 0;

    close_playlist(menu);
    browser_list_free(menu);

    path_t *path = path_clone(menu->browser.directory);
    uint64_t audio_us = get_ticks_us();

    config_names_start(path_get(path));
    result = dir_findfirst(path_get(path), &info);

    while (result == 0) {
        browser_poll_audio(&audio_us);
        config_names_add(info.d_name);
        bool hide = is_macos_leftover(info.d_name);

        if (!hide && !menu->settings.show_protected_entries) {
            path_push(path, info.d_name);
            hide = path_is_hidden(path);
            path_pop(path);
        }

        if (!menu->settings.show_saves_folder) {
            path_push(path, info.d_name);
            // Skip the "saves" directory if it is hidden (this is case sensitive)
            if (strcmp(info.d_name, SAVE_DIRECTORY_NAME) == 0) {
                hide = true;
            }
            path_pop(path);
        }

        if (!hide) {
            // Datel sidecar cheat files are ROM implementation details and clutter normal browsing.
            if (info.d_type != DT_DIR && string_ends_with_ignore_case(info.d_name, ".datel.txt")) {
                result = dir_findnext(path_get(path), &info);
                continue;
            }
            // Hide metadata/config sidecars from normal browsing.
            if (info.d_type != DT_DIR && string_ends_with_ignore_case(info.d_name, ".ini")) {
                result = dir_findnext(path_get(path), &info);
                continue;
            }

            if (!browser_reserve_entry_capacity(menu, &directory_capacity, 1)) {
                path_free(path);
                browser_list_free(menu);
                return true;
            }

            entry_t *entry = &menu->browser.list[menu->browser.entries++];
            memset(entry, 0, sizeof(*entry));

            entry->name = strdup(info.d_name);
            if (!entry->name) {
                path_free(path);
                browser_list_free(menu);
                return true;
            }
            entry->path = NULL;

            if (info.d_type == DT_DIR) {
                entry->type = ENTRY_TYPE_DIR;
            } else if (file_has_extensions(entry->name, n64_rom_extensions)) {
                entry->type = ENTRY_TYPE_ROM;
            } else if (file_has_extensions(entry->name, disk_extensions)) {
                entry->type = ENTRY_TYPE_DISK;
            } else if (file_has_extensions(entry->name, patch_extensions)) {
                entry->type = ENTRY_TYPE_ROM_PATCH;
            } else if (file_has_extensions(entry->name, cheat_extensions)) {
                entry->type = ENTRY_TYPE_ROM_CHEAT;
            } else if (file_has_extensions(entry->name, emulator_extensions)) {
                entry->type = ENTRY_TYPE_EMULATOR;
            } else if (file_has_extensions(entry->name, save_extensions)) {
                entry->type = ENTRY_TYPE_SAVE;
            } else if (file_has_extensions(entry->name, image_extensions)) {
                entry->type = ENTRY_TYPE_IMAGE;
            } else if (file_has_extensions(entry->name, text_extensions)) {
                entry->type = ENTRY_TYPE_TEXT;
            } else if (file_has_extensions(entry->name, music_extensions)) {
                entry->type = ENTRY_TYPE_MUSIC;
            } else if (file_has_extensions(entry->name, archive_extensions)) {
                entry->type = ENTRY_TYPE_ARCHIVE;
            } else if (file_has_extensions(entry->name, playlist_extensions)) {
                entry->type = ENTRY_TYPE_PLAYLIST;
            } else {
                entry->type = ENTRY_TYPE_OTHER;
            }

            entry->size = info.d_size;
            entry->index = menu->browser.entries - 1;
        }

        result = dir_findnext(path_get(path), &info);
    }

    path_free(path);

    if (result < -1) {
        browser_list_free(menu);
        return true;
    }
    config_names_finish();

    browser_apply_sort(menu);

    if (menu->browser.entries > 0) {
        menu->browser.selected = 0;
        menu->browser.entry = &menu->browser.list[menu->browser.selected];
    }

    return false;
}

static bool reload_directory (menu_t *menu) {
    browser_history_clear();
    smart_results_clear();
    view_load_rom_forget(menu);

    if (menu->browser.playlist || menu->browser.archive) {
        // The path is a file here, listing it as a folder fails.
        return false;
    }

    int selected = menu->browser.selected;

    if (load_directory(menu)) {
        return true;
    }

    menu->browser.selected = selected;
    if (menu->browser.selected >= menu->browser.entries) {
        menu->browser.selected = menu->browser.entries - 1;
    }
    if (menu->browser.selected < 0 && menu->browser.entries > 0) {
        menu->browser.selected = 0;
    }
    menu->browser.entry = menu->browser.selected >= 0 ? &menu->browser.list[menu->browser.selected] : NULL;

    return false;
}

static bool push_directory (menu_t *menu, char *directory, bool archive) {
    path_t *previous_directory = path_clone(menu->browser.directory);

    path_push(menu->browser.directory, directory);
    browser_list_leave(menu, previous_directory);

    if (!archive && browser_list_restore(menu)) {
        menu->browser.selected = 0;
        menu->browser.entry = &menu->browser.list[0];
    } else if (archive ? load_archive(menu) : load_directory(menu)) {
        path_free(menu->browser.directory);
        menu->browser.directory = previous_directory;
        return true;
    }

    path_free(previous_directory);

    return false;
}

static bool pop_directory (menu_t *menu) {
    path_t *previous_directory = path_clone(menu->browser.directory);

    path_pop(menu->browser.directory);
    close_playlist(menu);
    browser_list_leave(menu, previous_directory);

    if (browser_list_restore(menu)) {
        path_free(previous_directory);
        return false;
    }
    if (load_directory(menu)) {
        path_free(menu->browser.directory);
        menu->browser.directory = previous_directory;
        return true;
    }

    for (uint16_t i = 0; i < menu->browser.entries; i++) {
        if (strcmp(menu->browser.list[i].name, path_last_get(previous_directory)) == 0) {
            menu->browser.selected = i;
            menu->browser.entry = &menu->browser.list[menu->browser.selected];
            break;
        }
    }

    path_free(previous_directory);

    return false;
}

static bool select_file (menu_t *menu, path_t *file) {
    path_t *previous_directory = path_clone(menu->browser.directory);
    path_t *target_file = NULL;

    const char *raw = file ? path_get(file) : NULL;
    if (raw == NULL || raw[0] == '\0') {
        path_free(previous_directory);
        return true;
    }

    if (strstr(raw, ":/") != NULL) {
        target_file = path_clone(file);
    } else if (raw[0] == '/') {
        // Backward compatibility: historical entries may store root-relative SD paths.
        char *raw_copy = strdup(raw);
        if (!raw_copy) {
            path_free(previous_directory);
            return true;
        }
        target_file = path_init(menu->storage_prefix, raw_copy);
        free(raw_copy);
    } else {
        target_file = path_init(menu->storage_prefix, "/");
        char *raw_copy = strdup(raw);
        if (!raw_copy) {
            path_free(previous_directory);
            path_free(target_file);
            return true;
        }
        path_push(target_file, raw_copy);
        free(raw_copy);
    }

    if (!target_file) {
        path_free(previous_directory);
        return true;
    }

    // The file may be new, for example extracted from an archive.
    browser_history_clear();
    smart_results_clear();
    path_free(menu->browser.directory);
    menu->browser.directory = path_clone(target_file);
    path_pop(menu->browser.directory);

    if (load_directory(menu)) {
        path_free(menu->browser.directory);
        menu->browser.directory = previous_directory;
        path_free(target_file);
        return true;
    }

    bool found = false;
    for (uint16_t i = 0; i < menu->browser.entries; i++) {
        if (strcmp(menu->browser.list[i].name, path_last_get(target_file)) == 0) {
            menu->browser.selected = i;
            menu->browser.entry = &menu->browser.list[menu->browser.selected];
            found = true;
            break;
        }
    }

    if (!found && menu->browser.entries > 0) {
        menu->browser.selected = 0;
        menu->browser.entry = &menu->browser.list[0];
    }

    path_free(target_file);
    path_free(previous_directory);

    return false;
}

/** Returns NULL, or what went wrong. */
static char *push_playlist (menu_t *menu, char *playlist) {
    path_t *previous_directory = path_clone(menu->browser.directory);

    path_push(menu->browser.directory, playlist);

    char *error = load_playlist(menu, previous_directory);
    if (error) {
        path_free(menu->browser.directory);
        menu->browser.directory = previous_directory;
        return error;
    }

    if (smart_scan) {
        // Keep showing the folder until the search is done.
        path_free(menu->browser.directory);
        menu->browser.directory = previous_directory;
        return NULL;
    }

    path_free(previous_directory);

    return NULL;
}

static void open_playlist (menu_t *menu, char *playlist) {
    char *error = push_playlist(menu, playlist);
    if (error) {
        // The folder listing is still good if the file could not be read.
        menu->browser.valid = (menu->browser.list != NULL);
        menu_show_error(menu, error);
    }
}

/** Continue the smart playlist search, and open the playlist at the end. */
static void smart_scan_run (menu_t *menu) {
    uint64_t start_us = get_ticks_us();
    smart_scan_status_t status;
    do {
        status = smart_scan_step();
        sound_poll_if_low();
    } while (status == SMART_SCAN_RUNNING && (get_ticks_us() - start_us) < SMART_SCAN_SLICE_US);

    if (status == SMART_SCAN_RUNNING) {
        return;
    }
    if (status == SMART_SCAN_READ_ERROR) {
        smart_scan_cancel();
        menu_show_error(menu, "The SD card couldn't be read.\n\nOpen the playlist again.");
        return;
    }
    if (status == SMART_SCAN_NO_MEMORY || !smart_scan_store_results()) {
        smart_scan_cancel();
        menu_show_error(menu, PLAYLIST_NO_MEMORY);
        return;
    }
    path_t *playlist = path_clone(smart_scan->playlist);
    smart_scan_cancel();
    open_playlist(menu, path_last_get(playlist));
    path_free(playlist);
}

static void open_pak_file (menu_t *menu) {
    const entry_t *entry = menu->browser.entry;
    path_t *path = entry->path ? path_create(entry->path) : path_clone_push(menu->browser.directory, entry->name);
    pak_file_open(menu, path_get(path), entry->name, MENU_MODE_BROWSER);
    path_free(path);
}

static void show_properties (menu_t *menu, void *arg) {
    menu->next_mode = menu->browser.entry->type == ENTRY_TYPE_ARCHIVED ? MENU_MODE_EXTRACT_FILE : MENU_MODE_FILE_INFO;
}

/* Search implementation extracted to browser_search.c */

static bool confirm_delete = false;

static void ask_to_delete (menu_t *menu, void *arg) {
    confirm_delete = true;
}

static void delete_entry (menu_t *menu) {
    path_t *path = path_clone_push(menu->browser.directory, menu->browser.entry->name);

    if (remove(path_get(path))) {
        menu->browser.valid = false;
        if (menu->browser.entry->type == ENTRY_TYPE_DIR) {
            menu_show_error(menu, "Couldn't delete directory\nDirectory might not be empty");
        } else {
            menu_show_error(menu, "Couldn't delete file");
        }
        path_free(path);
        return;
    }
    disk_library_forget();
    library_check_set_missing(path_get(path));

    path_free(path);

    if (reload_directory(menu)) {
        menu->browser.valid = false;
        menu_show_error(menu, "Couldn't refresh directory contents after delete operation");
    }
}

static void extract_entry (menu_t *menu, void *arg) {
    menu->load_pending.extract_file = true;
    menu->next_mode = MENU_MODE_EXTRACT_FILE;
}

static void set_default_directory (menu_t *menu, void *arg) {
    free(menu->settings.default_directory);
    menu->settings.default_directory = strdup(strip_fs_prefix(path_get(menu->browser.directory)));
    settings_save(&menu->settings);
}

static void set_sort_mode (menu_t *menu, void *arg) {
    menu->browser.sort_mode = (browser_sort_t)(uintptr_t)arg;
    if (!menu->browser.playlist) {
        menu->settings.browser_sort_mode = (int)menu->browser.sort_mode;
        settings_save(&menu->settings);
    }
    browser_apply_sort(menu);
}

static int get_sort_mode_selection (menu_t *menu) {
    switch (menu->browser.sort_mode) {
        case BROWSER_SORT_ZA: return 1;
        case BROWSER_SORT_CUSTOM: return 2;
        default: return 0;
    }
}

static component_context_menu_t sort_context_menu = {
    .get_default_selection = get_sort_mode_selection,
    .list = {
        { .text = "A to Z", .action = set_sort_mode, .arg = (void *)(uintptr_t)BROWSER_SORT_AZ },
        { .text = "Z to A", .action = set_sort_mode, .arg = (void *)(uintptr_t)BROWSER_SORT_ZA },
        { .text = "Original order", .action = set_sort_mode, .arg = (void *)(uintptr_t)BROWSER_SORT_CUSTOM },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static void set_random_mode(menu_t *menu, void *arg) {
    int mode = (int)(intptr_t)arg;
    if (mode < RANDOM_MODE_ANY_GAME || mode > RANDOM_MODE_SMART) {
        mode = RANDOM_MODE_ANY_GAME;
    }
    menu->settings.browser_random_mode = mode;
    settings_save(&menu->settings);
}

static int get_random_mode_selection(menu_t *menu) {
    if (!menu) {
        return 0;
    }
    if (menu->settings.browser_random_mode < RANDOM_MODE_ANY_GAME || menu->settings.browser_random_mode > RANDOM_MODE_SMART) {
        return 0;
    }
    return menu->settings.browser_random_mode;
}

static component_context_menu_t random_mode_context_menu = {
    .get_default_selection = get_random_mode_selection,
    .list = {
        { .text = "Any game", .action = set_random_mode, .arg = (void *)(intptr_t)RANDOM_MODE_ANY_GAME },
        { .text = "Unplayed", .action = set_random_mode, .arg = (void *)(intptr_t)RANDOM_MODE_UNPLAYED },
        { .text = "Underplayed", .action = set_random_mode, .arg = (void *)(intptr_t)RANDOM_MODE_UNDERPLAYED },
        { .text = "Favorites", .action = set_random_mode, .arg = (void *)(intptr_t)RANDOM_MODE_FAVORITES },
        { .text = "Smart", .action = set_random_mode, .arg = (void *)(intptr_t)RANDOM_MODE_SMART },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static void toggle_grid (menu_t *menu, void *arg) {
    (void)arg;
    browser_grid_toggle(menu);
}

static component_context_menu_t entry_context_menu = {
    .list = {
        { .text = "File info", .action = show_properties },
        { .text = "Sort...", .submenu = &sort_context_menu },
        { .text = "Random mode...", .submenu = &random_mode_context_menu },
        { .text = "Start in this folder", .action = set_default_directory },
        { .text = "Delete...", .action = ask_to_delete },
        { .action = toggle_grid },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static component_context_menu_t playlist_context_menu = {
    .list = {
        { .text = "File info", .action = show_properties },
        { .text = "Sort...", .submenu = &sort_context_menu },
        { .text = "Random mode...", .submenu = &random_mode_context_menu },
        { .action = toggle_grid },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static component_context_menu_t archive_context_menu = {
    .list = {
        { .text = "File info", .action = show_properties },
        { .text = "Extract", .action = extract_entry },
        { .text = "Sort...", .submenu = &sort_context_menu },
        { .text = "Random mode...", .submenu = &random_mode_context_menu },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

/** The last item is only there when the folder has games. */
static void show_file_menu (menu_t *menu, component_context_menu_t *context_menu) {
    if (context_menu != &archive_context_menu) {
        int last = 0;
        while (context_menu->list[last].action != toggle_grid) {
            last++;
        }
        context_menu->list[last].text = !browser_grid_is_available(menu) ? NULL
            : browser_grid_is_enabled(menu) ? "Show list" : "Show covers";
        ui_components_context_menu_init(context_menu);
    }
    ui_components_context_menu_show(context_menu);
}

static void set_menu_next_mode (menu_t *menu, void *arg) {
    menu_mode_t next_mode = (menu_mode_t) (arg);
    menu->next_mode = next_mode;
}

static component_context_menu_t settings_context_menu = {
    .list = {
        { .text = "Search...", .action = browser_search_open },
        { .text = "Controller Pak", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_CONTROLLER_PAK) },
        { .text = "Virtual paks", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_VIRTUAL_PAKS) },
        { .text = "Settings", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_SETTINGS_EDITOR) },
        { .text = "Date and time", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_RTC) },
        { .text = "Menu information", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_CREDITS) },
        { .text = "Flashcart information", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_FLASHCART) },
        { .text = "N64 information", .action = set_menu_next_mode, .arg = (void *) (MENU_MODE_SYSTEM_INFO) },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static bool grid_busy = false;

/** Load the page of the selected game a bit per frame, so that it opens at once. */
static void roll_start (menu_t *menu, int target, bool use_grid) {
    int steps = use_grid ? 8 : 12;
    int before = target > menu->browser.selected ? target : menu->browser.entries - 1 - target;
    roll.target = target;
    roll.steps = steps < before ? steps : before;
    roll.next_at = ui_clock_ticks();
}

/** Returns true if the selection moved. */
static bool roll_update (menu_t *menu) {
    if (roll.steps == 0) {
        return false;
    }
    bool pressed = menu->actions.go_up || menu->actions.go_down || menu->actions.go_left || menu->actions.go_right
        || menu->actions.enter || menu->actions.back || menu->actions.options || menu->actions.settings
        || menu->actions.lz_context || menu->actions.toggle_view;
    if (!pressed && (int32_t)(ui_clock_ticks() - roll.next_at) < 0) {
        return false;
    }
    roll.steps = pressed ? 0 : roll.steps - 1;
    roll.next_at = ui_clock_ticks() + (roll.steps > 4 ? 1 : 6 - roll.steps);
    bool from_above = roll.target > menu->browser.selected;
    menu->browser.selected = from_above ? roll.target - roll.steps : roll.target + roll.steps;
    menu->browser.entry = &menu->browser.list[menu->browser.selected];
    ui_components_cover_move_stop();
    sound_play_effect(SFX_CURSOR);
    return true;
}

static void prepare_page (menu_t *menu) {
    static const entry_t *selected = NULL;
    static uint32_t selected_at = 0;

    if (menu->next_mode != MENU_MODE_BROWSER) {
        if (menu->next_mode != MENU_MODE_LOAD_ROM) {
            view_load_rom_forget(menu);
        }
        return;
    }

    if (browser_search_is_active()) {
        char *rom = browser_search_get_selected_rom(menu);
        view_load_rom_prepare_selected(menu, rom);
        free(rom);
        selected = NULL;
        return;
    }

    const entry_t *entry = menu->browser.entry;
    if (entry != selected) {
        view_load_rom_forget(menu);
        selected = entry;
        selected_at = ui_clock_ticks();
    }
    if (!grid_busy && ui_clock_ticks() - selected_at >= PREPARE_PAGE_TICKS) {
        library_check_poll();
    }
    if (!entry || entry->type != ENTRY_TYPE_ROM || grid_busy || playlist_override.background_step != BACKGROUND_IDLE
        || ui_components_background_is_busy() || ui_clock_ticks() - selected_at < PREPARE_PAGE_TICKS) {
        return;
    }

    char *path = browser_entry_path(menu, menu->browser.selected);
    if (path) {
        // The browser has just read the directory itself, except for the games of a playlist.
        if (!entry->path || read_ahead_directory(path)) {
            view_load_rom_prepare(menu, path);
        }
        free(path);
    }
}

static void process (menu_t *menu) {
    component_context_menu_t *active_context_menu = &entry_context_menu;
    if (menu->browser.archive) {
        active_context_menu = &archive_context_menu;
    } else if (menu->browser.playlist) {
        active_context_menu = &playlist_context_menu;
    }

    if (ui_components_context_menu_process(menu, active_context_menu)) {
        return;
    }

    if (ui_components_context_menu_process(menu, &settings_context_menu)) {
        return;
    }

    if (confirm_delete) {
        if (menu->actions.enter || menu->actions.back) {
            confirm_delete = false;
            sound_play_effect(menu->actions.enter ? SFX_ENTER : SFX_EXIT);
        }
        if (menu->actions.enter) {
            delete_entry(menu);
        }
        return;
    }

    if (browser_search_process(menu)) {
        return;
    }

    int scroll_speed = menu->actions.go_fast ? 10 : 1;
    bool moved_selection = roll_update(menu);
    bool use_grid = browser_grid_is_enabled(menu);

    if (menu->browser.entries > 1) {
        bool moved = false;
        if (use_grid) {
            const int grid_cols = 4;
            const int page_size = 12;
            if (menu->actions.go_up) {
                menu->browser.selected -= (menu->actions.go_fast ? page_size : grid_cols);
                moved = true;
            } else if (menu->actions.go_down) {
                menu->browser.selected += (menu->actions.go_fast ? page_size : grid_cols);
                moved = true;
            } else if (menu->actions.go_left && !menu->actions.go_fast) {
                menu->browser.selected -= 1;
                moved = true;
            } else if (menu->actions.go_right && !menu->actions.go_fast) {
                menu->browser.selected += 1;
                moved = true;
            }
        } else {
            if (menu->actions.go_up) {
                menu->browser.selected -= scroll_speed;
                moved = true;
            } else if (menu->actions.go_down) {
                menu->browser.selected += scroll_speed;
                moved = true;
            }
        }

        if (moved) {
            moved_selection = true;
            if (menu->browser.selected < 0) {
                menu->browser.selected = 0;
            }
            if (menu->browser.selected >= menu->browser.entries) {
                menu->browser.selected = menu->browser.entries - 1;
            }
            sound_play_effect(SFX_CURSOR);
            ui_components_cover_move_stop();
            if (menu->actions.go_fast) {
                fast_scroll_at = ui_clock_ticks();
            }
        }
        menu->browser.entry = &menu->browser.list[menu->browser.selected];
    }

    if (menu->actions.toggle_view && browser_grid_is_available(menu)) {
        browser_grid_toggle(menu);
        sound_play_effect(SFX_SETTING);
        return;
    }

    if (menu->actions.lz_context && menu->browser.entries > 1) {
        int next = browser_pick_random_index(menu);
        if (next >= 0 && next < menu->browser.entries) {
            roll_start(menu, next, use_grid);
        }
    }

    // Let the playlist background have the PNG decoder before the thumbnails queue up.
    grid_busy = browser_grid_prepare(menu, moved_selection || playlist_override.background_step != BACKGROUND_IDLE);

    // Fail-safe: in empty directories/playlists, allow A or B to go up one level.
    if (menu->browser.entries == 0 &&
        (menu->actions.enter || menu->actions.back) &&
        !browser_is_picker_root(menu) &&
        !path_is_root(menu->browser.directory)) {
        if (pop_directory(menu)) {
            menu->browser.valid = false;
            menu_show_error(menu, "Couldn't open last directory");
        }
        sound_play_effect(SFX_EXIT);
        return;
    }

    if (menu->actions.enter && menu->browser.entry) {
        sound_play_effect(SFX_ENTER);
        if (browser_try_pick_menu_music_file(menu)) {
            return;
        }
        if (browser_try_pick_screensaver_logo_file(menu)) {
            return;
        }
        switch (menu->browser.entry->type) {
            case ENTRY_TYPE_ARCHIVE:
                if (push_directory(menu, menu->browser.entry->name, true)) {
                    menu->browser.valid = false;
                    menu_show_error(menu, "Couldn't open file archive");
                }
                break;
            case ENTRY_TYPE_PLAYLIST:
                open_playlist(menu, menu->browser.entry->name);
                break;
            case ENTRY_TYPE_ARCHIVED:
                menu->next_mode = MENU_MODE_EXTRACT_FILE;
                break;
            case ENTRY_TYPE_DIR:
                if (push_directory(menu, menu->browser.entry->name, false)) {
                    menu->browser.valid = false;
                    menu_show_error(menu, "Couldn't open next directory");
                }
                break;
            case ENTRY_TYPE_DISK:
                menu->load.back_mode = MENU_MODE_BROWSER;
                menu->next_mode = MENU_MODE_LOAD_DISK;
                break;
            case ENTRY_TYPE_EMULATOR:
                menu->next_mode = MENU_MODE_LOAD_EMULATOR;
                break;
            case ENTRY_TYPE_IMAGE:
                menu->next_mode = MENU_MODE_IMAGE_VIEWER;
                break;
            case ENTRY_TYPE_MUSIC:
                menu->next_mode = MENU_MODE_MUSIC_PLAYER;
                break;
            case ENTRY_TYPE_ROM:
                path_free(menu->load.rom_path);
                menu->load.rom_path = NULL;
                menu->load.back_mode = MENU_MODE_BROWSER;
                menu->next_mode = MENU_MODE_LOAD_ROM;
                if (use_grid) {
                    browser_grid_leave_to_game(menu);
                }
                break;
            case ENTRY_TYPE_ROM_CHEAT:
                menu->next_mode = MENU_MODE_FILE_INFO; // FIXME: Implement MENU_MODE_LOAD_ROM_CHEAT.
                break;
            case ENTRY_TYPE_ROM_PATCH:
                menu->next_mode = MENU_MODE_FILE_INFO; // FIXME: Implement MENU_MODE_LOAD_ROM_PATCH.
                break;
            case ENTRY_TYPE_TEXT:
                menu->next_mode = MENU_MODE_TEXT_VIEWER;
                break;

            default:
                if (pak_file_is_pak(menu->browser.entry->name) || pak_file_is_note(menu->browser.entry->name)) {
                    open_pak_file(menu);
                } else {
                    menu->next_mode = MENU_MODE_FILE_INFO;
                }
                break;
        }
    } else if (menu->actions.back && browser_is_picker_root(menu)) {
        browser_close_picker(menu, menu->browser.picker_return_mode ? menu->browser.picker_return_mode : MENU_MODE_BROWSER);
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.back && !path_is_root(menu->browser.directory)) {
        if (pop_directory(menu)) {
            menu->browser.valid = false;
            menu_show_error(menu, "Couldn't open last directory");
        }
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.options && menu->browser.entry) {
        show_file_menu(menu, active_context_menu);
        sound_play_effect(SFX_SETTING);
    } else if (menu->actions.settings) {
        ui_components_context_menu_show(&settings_context_menu);
        sound_play_effect(SFX_SETTING);
    } else if ((!use_grid || menu->actions.go_fast) && menu->actions.go_right) {
        menu->next_mode = MENU_MODE_HISTORY;
        sound_play_effect(SFX_CURSOR);
    } else if ((!use_grid || menu->actions.go_fast) && menu->actions.go_left) {
        menu->next_mode = library_index_count() > 0 || library_index_is_loading() ? MENU_MODE_DISCOVER : MENU_MODE_PLAYTIME;
        sound_play_effect(SFX_CURSOR);
    }
}

static bool has_games (menu_t *menu) {
    for (int i = 0; i < menu->browser.entries; i++) {
        if (browser_entry_is_game(&menu->browser.list[i])) {
            return true;
        }
    }
    return false;
}

static const char *get_open_text (menu_t *menu) {
    if (!menu->browser.entry) {
        return "";
    }
    switch (menu->browser.entry->type) {
        case ENTRY_TYPE_MUSIC: return menu->browser.picker == BROWSER_PICKER_MENU_BGM ? "A: Choose | " : "A: Play | ";
        case ENTRY_TYPE_IMAGE: return menu->browser.picker == BROWSER_PICKER_SCREENSAVER_LOGO ? "A: Choose | " : "A: Open | ";
        case ENTRY_TYPE_ROM_CHEAT:
        case ENTRY_TYPE_ROM_PATCH:
        case ENTRY_TYPE_SAVE:
        case ENTRY_TYPE_OTHER: return "A: Info | ";
        default: return "A: Open | ";
    }
}

static void draw_actions (menu_t *menu, bool use_grid) {
    int entry_style = menu->browser.entries == 0 ? STL_GRAY : STL_DEFAULT;
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "%s%s\n"
        "^%02XB: Back^00 | ^%02XL: Random^00",
        get_open_text(menu),
        use_grid ? "C◀ ▶: Tabs" : "◀ ▶: Tabs",
        path_is_root(menu->browser.directory) ? STL_GRAY : STL_DEFAULT,
        has_games(menu) ? STL_DEFAULT : STL_GRAY
    );
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_RIGHT, VALIGN_TOP,
        "Start: Search, settings\n"
        "^%02XR: Options^00",
        entry_style
    );
}

/** The names fly past too fast to read them. */
static void draw_letter (menu_t *menu, int top) {
    bool scrolls_fast = fast_scroll_at != 0 && ui_clock_ticks() - fast_scroll_at < LETTER_TICKS;
    if (!scrolls_fast || menu->browser.sort_mode == BROWSER_SORT_CUSTOM || menu->browser.entries < LETTER_ENTRIES) {
        return;
    }
    char letter = toupper((unsigned char)menu->browser.entry->name[0]);
    if ((letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9')) {
        ui_components_list_draw_letter(letter, top, menu->browser.entries, menu->browser.selected);
    }
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();

    ui_components_tabs_common_draw(0);

    ui_components_layout_draw_tabbed();

    bool use_grid = browser_grid_is_enabled(menu);

    if (browser_search_is_active()) {
        browser_search_draw(menu);
    }

    if (!browser_search_is_active() && use_grid) {
        browser_grid_draw(menu);
        draw_letter(menu, 24);     // Below the name
    } else if (!browser_search_is_active()) {
        if (menu->browser.entries == 0) {
            ui_components_main_text_draw(STL_GRAY, ALIGN_CENTER, VALIGN_CENTER, "Nothing here.");
        }
        ui_components_list_draw(0, menu->browser.entries, menu->browser.selected, browser_entry_get_row, menu);
        draw_letter(menu, 0);
    }

    if (browser_search_is_active()) {
        browser_search_draw_actions();
    } else {
        draw_actions(menu, use_grid);
    }
    ui_components_actions_bar_clock_draw(menu->current_time);

    if (!browser_search_is_active()) {
        if (menu->browser.archive) {
            ui_components_context_menu_draw(&archive_context_menu);
        } else if (menu->browser.playlist) {
            ui_components_context_menu_draw(&playlist_context_menu);
        } else {
            ui_components_context_menu_draw(&entry_context_menu);
        }

        ui_components_context_menu_draw(&settings_context_menu);
    }

    if (confirm_delete && menu->browser.entry) {
        ui_components_messagebox_draw("Delete %s?\n\nA: Delete   B: Cancel", menu->browser.entry->name);
    }

    if (smart_scan) {
        ui_components_loader_draw(0.0f, "Searching library...");
    }

    canvas_show();
}

void view_browser_open_menu (menu_t *menu) {
    open_menu = true;
    menu->next_mode = MENU_MODE_BROWSER;
    sound_play_effect(SFX_SETTING);
}

void view_browser_init (menu_t *menu) {
    if (!menu->browser.valid) {
        ui_components_context_menu_init(&entry_context_menu);
        ui_components_context_menu_init(&archive_context_menu);
        ui_components_context_menu_init(&playlist_context_menu);
        ui_components_context_menu_init(&settings_context_menu);
        browser_history_clear();
        if (load_directory(menu)) {
            path_free(menu->browser.directory);
            menu->browser.directory = path_init(menu->storage_prefix, "");
            menu_show_error(menu, "Error while opening initial directory");
        } else {
            menu->browser.valid = true;
        }
    }

    if (menu->next_mode == MENU_MODE_BROWSER && !menu->virtual_pak_later && virtual_pak_is_pending(NULL)) {
        // After a game: save the virtual pak and put the player's own saves back.
        menu->next_mode = MENU_MODE_VIRTUAL_PAKS;
        return;
    }

    if (menu->browser.select_file) {
        if (select_file(menu, menu->browser.select_file)) {
            menu->browser.valid = false;
            menu_show_error(menu, "Error while navigating to file");
        }
        path_free(menu->browser.select_file);
        menu->browser.select_file = NULL;
    }

    if (open_menu) {
        open_menu = false;
        ui_components_context_menu_show(&settings_context_menu);
    }

    if (menu->browser.reload) {
        menu->browser.reload = false;
        if (reload_directory(menu)) {
            menu_show_error(menu, "Error while reloading current directory");
            menu->browser.valid = false;
        }
    }
}

void view_browser_display (menu_t *menu, surface_t *display) {
    if (smart_scan) {
        if (menu->actions.back) {
            sound_play_effect(SFX_EXIT);
            smart_scan_cancel();
        }
        draw(menu, display);
        if (smart_scan) {
            smart_scan_run(menu);
        }
        return;
    }

    process(menu);

    draw(menu, display);
    browser_apply_playlist_overrides_deferred(menu);
    prepare_page(menu);
}
