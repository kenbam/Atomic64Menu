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

#include <rdk.h>

#include "../actions.h"
#include "../cart_load.h"
#include "../disk_library.h"
#include "../folder_list.h"
#include "../favorites.h"
#include "../fonts.h"
#include "../game_check.h"
#include "../library_check.h"
#include "../list_view.h"
#include "../library_index.h"
#include "../library_roll.h"
#include "../look.h"
#include "../manuals.h"
#include "../png_decoder.h"
#include "../rom_info.h"
#include "../ui_components/constants.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/memory.h"
#include "pak_file.h"
#include "views.h"
#include "../browser_entry.h"
#include "../browser_grid.h"
#include "../cover_pack.h"
#include "../browser_history.h"
#include "../browser_search.h"
#include "../menu.h"
#include "../mp3_player.h"
#include "../menu_paths.h"
#include "../random_game.h"
#include "../read_ahead.h"
#include "../screensaver.h"
#include "../sound.h"
#include "../start_menu.h"
#include "../ui_clock.h"
#include "../wav64_file.h"

#define LETTER_TICKS        (12)    // How long the letter stays after the list stops
#define LETTER_ENTRIES      (60)    // Shorter lists don't show it

#define PLAYLIST_MAX_BYTES      (4 * 1024 * 1024)
#define PLAYLIST_MAX_LINE       (1200)
#define PLAYLIST_READ_BUFFER    (32 * 1024)
#define GAME_DIRECTIVE          "#SC64_GAME="    // A game by its code, wherever it is on the card
#define PLAYLIST_NO_MEMORY      "There is not enough memory for this playlist.\n\nMake it shorter."
#define MEMORY_RESERVE          (64 * 1024)     // For drawing, music and the page of a game
#define MEMORY_CHECK_ENTRIES    (64)

static const char *n64_rom_extensions[] = { "z64", "n64", "v64", "rom", NULL };

typedef struct {
    char *theme;
    char *bgm;
    char *bg;
    char *screensaver_logo;
    int viz_style;
    int viz_intensity;
    int text_panel_enabled;
    int text_panel_alpha;
    list_view_t view;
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

static void browser_poll_audio(uint64_t *last_us) {
    if (get_ticks_us() - *last_us > 5000) {
        sound_poll_if_low();
        *last_us = get_ticks_us();
    }
}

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
    directory_t dirs[SMART_SCAN_MAX_DEPTH];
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
    name_block_t *names;    // The text of the paths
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
static bool opening_folder = false;     // The selected one is being read
static bool open_search = false;        // Another tab wants it
static menu_mode_t search_opened_from;

/** The random game is not selected at once: the list rolls on to it, slower and slower. */
static struct {
    int target;
    int steps;      // Rows left, 0 when it does not roll
    uint32_t next_at;
} roll;

static char *trim_line (char *line);
static void smart_scan_cancel(void);
static void smart_results_clear(void);
static char *browser_entry_path(menu_t *menu, int index);
static bool browser_picker_is_active(menu_t *menu);
static bool browser_is_picker_root(menu_t *menu);
static void browser_close_picker(menu_t *menu, menu_mode_t next_mode);
static bool browser_try_pick_menu_music_file(menu_t *menu);
static bool load_directory(menu_t *menu);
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

/** Not all files are in its lists, so they can't be kept for the other views of the same folders. */
static bool picker_leaves_files_out(browser_picker_t picker) {
    return picker == BROWSER_PICKER_START_FOLDER || picker == BROWSER_PICKER_SONGS;
}

static void browser_close_picker(menu_t *menu, menu_mode_t next_mode) {
    if (!menu) {
        return;
    }

    if (picker_leaves_files_out(menu->browser.picker)) {
        browser_history_clear();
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
    if (menu->mode == next_mode) {
        view_browser_init(menu);
    }
}

void view_browser_pick (menu_t *menu, browser_picker_t picker, const char *directory, const char *current, menu_mode_t return_mode) {
    path_t *root = path_init(menu->storage_prefix, (char *)directory);
    directory_create(path_get(root));

    if (!browser_picker_is_active(menu)) {
        if (!menu->browser.list && !menu->browser.select_file) {
            // The menu started on another tab. The way back needs the selected file.
            load_directory(menu);
        }
        path_free(menu->browser.picker_return_file);
        // After another picker, the browser was not back in its folder yet.
        menu->browser.picker_return_file = path_clone(menu->browser.select_file ? menu->browser.select_file : menu->browser.directory);
        if (!menu->browser.select_file && menu->browser.entry && !menu->browser.playlist && !menu->browser.archive) {
            path_push(menu->browser.picker_return_file, menu->browser.entry->name);
        }
    }
    path_free(menu->browser.select_file);
    menu->browser.select_file = NULL;
    size_t length = path_is_root(root) ? 0 : strlen(directory);
    if (picker_leaves_files_out(picker)) {
        browser_history_clear();
    }
    if (current && strncasecmp(current, directory, length) == 0 && current[length] == '/' && current[length + 1]) {
        path_t *file = path_init(menu->storage_prefix, (char *)current);
        if (file && (file_exists(path_get(file)) || (picker == BROWSER_PICKER_START_FOLDER && directory_exists(path_get(file))))) {
            menu->browser.select_file = file;
        } else {
            path_free(file);
        }
    }
    path_free(menu->browser.picker_root);
    menu->browser.picker_root = path_clone(root);
    path_free(menu->browser.directory);
    menu->browser.directory = root;
    menu->browser.valid = false;
    menu->browser.reload = false;
    menu->browser.picker = picker;
    menu->browser.picker_return_mode = return_mode;
    menu->next_mode = MENU_MODE_BROWSER;
    if (menu->mode == MENU_MODE_BROWSER) {
        view_browser_init(menu);
    }
}

static bool browser_try_pick_menu_music_file(menu_t *menu) {
    if (!menu || menu->browser.picker != BROWSER_PICKER_MENU_BGM || !menu->browser.entry) {
        return false;
    }

    if (menu->browser.entry->type != ENTRY_TYPE_MUSIC) {
        if (menu->browser.entry->type != ENTRY_TYPE_DIR) {
            menu_show_error(menu, "Choose an MP3 or WAV64 file.");
            return true;
        }
        return false;
    }

    char *entry_path = browser_entry_path(menu, menu->browser.selected);
    if (!entry_path) {
        menu_show_error(menu, ERROR_TEXT_MEMORY);
        return true;
    }
    mp3player_err_t err = mp3player_check(entry_path);
    if (err != MP3PLAYER_OK) {
        free(entry_path);
        menu_show_error(menu, mp3player_error_text(err));
        return true;
    }
    settings_set_string(&menu->settings.bgm_file, strip_fs_prefix(entry_path));
    free(entry_path);
    menu->bgm_reload_requested = true;
    settings_save(&menu->settings);
    browser_close_picker(menu, MENU_MODE_SETTINGS_EDITOR);
    view_settings_tell_music_waits(menu);
    return true;
}

static bool browser_try_pick_screensaver_logo_file(menu_t *menu) {
    if (!menu || menu->browser.picker != BROWSER_PICKER_SCREENSAVER_LOGO || !menu->browser.entry) {
        return false;
    }

    if (menu->browser.entry->type != ENTRY_TYPE_IMAGE) {
        if (menu->browser.entry->type != ENTRY_TYPE_DIR) {
            menu_show_error(menu, "Choose a PNG picture.");
            return true;
        }
        return false;
    }

    char *entry_path = browser_entry_path(menu, menu->browser.selected);
    if (!entry_path) {
        menu_show_error(menu, ERROR_TEXT_MEMORY);
        return true;
    }
    settings_set_string(&menu->settings.screensaver_logo_file, strip_fs_prefix(entry_path));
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

    browser_grid_refresh();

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

static bool get_game_path(menu_t *menu, int index, char *out, size_t size) {
    if (!browser_entry_is_game(&menu->browser.list[index])) {
        return false;
    }
    char *path = browser_entry_path(menu, index);
    if (path) {
        snprintf(out, size, "%s", path);
    }
    free(path);
    return path != NULL;
}

static browser_screen_t browser_get_screen (menu_t *menu) {
    return (browser_screen_t) {
        .list = menu->browser.list,
        .names = menu->browser.names,
        .entries = menu->browser.entries,
        .selected = menu->browser.selected,
        .sort_mode = menu->browser.sort_mode,
    };
}

/** The last answer of view_browser_can_be_grid(). */
static struct {
    bool is_known;
    bool no_pack;
    int library;
    bool result;
} can_be_grid;

static void browser_list_reset (menu_t *menu) {
    browser_grid_refresh();
    can_be_grid.is_known = false;
    if (menu->browser.archive) {
        mz_zip_reader_end(&menu->browser.zip);
    }
    menu->browser.archive = false;
    menu->browser.playlist = false;

    menu->browser.list = NULL;
    menu->browser.names = NULL;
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
    menu->browser.names = screen.names;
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
    browser_grid_leave(NULL, false);
    browser_list_free(menu);

    mz_zip_zero_struct(&menu->browser.zip);
    if (!mz_zip_reader_init_file(&menu->browser.zip, path_get(menu->browser.directory), 0)) {
        return true;
    }

    menu->browser.archive = true;
    mz_uint file_count = mz_zip_reader_get_num_files(&menu->browser.zip);
    if (file_count > FOLDER_ENTRIES_MAX) {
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

        entry->name = name_blocks_add(&menu->browser.names, info.m_filename);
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
        playlist_override.background_applied = err == PNG_ERR_OUT_OF_MEM;   // To try again when the browser opens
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
    name_blocks_free(&results->names);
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
    if (needed < 0 || needed > FOLDER_ENTRIES_MAX) {
        return false;
    }
    if (*capacity >= needed) {
        return true;
    }

    int next_capacity = (*capacity > 0) ? *capacity : 16;
    while (next_capacity < needed) {
        next_capacity *= 2;
        if (next_capacity > FOLDER_ENTRIES_MAX) {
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

/** Append a ROM to the list, with a copy of the path. */
static bool browser_append_rom(menu_t *menu, const char *rom_path, int *capacity) {
    if (!browser_has_memory(menu->browser.entries, 0) || !browser_reserve_entry_capacity(menu, capacity, 1)) {
        return false;
    }
    char *path = name_blocks_add(&menu->browser.names, rom_path);
    if (!path) {
        return false;
    }

    menu->browser.list[menu->browser.entries] = (entry_t) {
        .name = file_basename(path),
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
    entry->path = name_blocks_add(&menu->browser.names, entry_path);
    entry->name = entry->path ? file_basename(entry->path) : NULL;
    entry->type = ENTRY_TYPE_TEXT;
    entry->size = -1;

    if (!entry->path) {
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
        directory_close(&smart_scan->dirs[--smart_scan->depth]);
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

/** Returns false if the card can't be read. A folder that doesn't exist or can't be found because of damage is skipped. */
static bool smart_scan_enter_dir(void) {
    directory_t *directory = &smart_scan->dirs[smart_scan->depth];
    directory_result_t result = DIRECTORY_MISSING;
    if (smart_scan->depth < SMART_SCAN_MAX_DEPTH) {
        result = directory_open(directory, path_get(smart_scan->path));
    }
    if (result == DIRECTORY_MORE) {
        smart_scan->depth++;
    } else if (smart_scan->depth > 0) {
        path_pop(smart_scan->path);
    }
    return result != DIRECTORY_ERROR || directory->is_damaged || directory->has_bad_name;
}

/** What the list of games knows is enough for most playlists, so that no ROM has to be read. */
static bool smart_scan_ask_library(void) {
    const smart_playlist_query_t *query = &smart_scan->query;
    if (query->modes_contains[0] || query->description_contains[0] || query->filter_age) {
        return false;
    }
    int index = library_index_find(path_get(smart_scan->path), 0);
    const library_facts_t *facts = index >= 0 ? library_index_get_facts(index) : NULL;
    if (!facts) {
        return false;
    }
    const library_game_t *game = library_index_get(index);
    rom_info_t *rom_info = &smart_scan->rom_info;
    #define COPY(field, text) strlcpy(rom_info->metadata.field, library_index_text(text), sizeof(rom_info->metadata.field))
    COPY(name, game->title);
    COPY(author, facts->publisher);
    COPY(developer, facts->flags & LIBRARY_DEVELOPER_UNKNOWN ? 0 : game->developer);
    COPY(genre, facts->genres);
    COPY(series, facts->series);
    #undef COPY
    rom_info->metadata.release_year = game->year ? game->year : -1;
    rom_info->metadata.players_min = game->players_max ? game->players_min : -1;
    rom_info->metadata.players_max = game->players_max ? game->players_max : -1;
    memcpy(rom_info->game_code, game->game_code, sizeof(game->game_code));
    return true;
}

static bool smart_scan_read_rom(void) {
    rom_load_options_t options = {
        .include_config = false,
        .include_long_description = smart_playlist_query_needs_long_description(&smart_scan->query),
    };
    memset(&smart_scan->rom_info, 0, sizeof(smart_scan->rom_info));
    return rom_config_load_ex(smart_scan->path, &smart_scan->rom_info, &options) == ROM_OK;
}

/** Check the ROM at the current path. Returns false when out of memory. */
static bool smart_scan_check_rom(void) {
    if (!(smart_scan_ask_library() || smart_scan_read_rom()) ||
        !smart_playlist_matches(&smart_scan->query, &smart_scan->rom_info) ||
        smart_scan->count >= FOLDER_ENTRIES_MAX) {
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

    directory_t *directory = &smart_scan->dirs[smart_scan->depth - 1];
    directory_result_t result = directory_next(directory);
    char *name = (char *)directory->name;
    if (result == DIRECTORY_ERROR && !directory->is_damaged) {
        return SMART_SCAN_READ_ERROR;
    }
    if (result != DIRECTORY_MORE) {
        if (--smart_scan->depth > 0) {
            path_pop(smart_scan->path);
        }
    } else if (directory->is_directory) {
        if (smart_playlist_should_scan_dir(name)) {
            path_push(smart_scan->path, name);
            return smart_scan_enter_dir() ? SMART_SCAN_RUNNING : SMART_SCAN_READ_ERROR;
        }
    } else if (file_has_extensions(name, n64_rom_extensions) && !is_macos_leftover(name)) {
        path_push(smart_scan->path, name);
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

    smart_scan->count = unique;
    for (int i = 0; i < unique; i++) {
        results.paths[i] = name_blocks_add(&results.names, matches[i].path);
        if (!results.paths[i]) {
            smart_results_free(&results);
            return false;
        }
        smart_playlist_match_free(&matches[i]);
        matches[i] = (smart_playlist_match_t) { 0 };
    }
    results.count = unique;
    results.bytes = name_blocks_size(results.names) + unique * sizeof(char *);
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
            props->view = LIST_VIEW_GRID;
        } else if (strcasecmp(value, "LIST") == 0) {
            props->view = LIST_VIEW_LIST;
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
    list_view_set_wish(LIST_VIEW_NOT_CHOSEN);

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
    bool want_grid_view = props->view != LIST_VIEW_NOT_CHOSEN;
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
        list_view_set_wish(props->view);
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
        png_err_t err = ui_components_background_decode(playlist_override.background_path, playlist_background_callback);
        playlist_override.background_loading = (err == PNG_OK);
        playlist_override.background_applied = playlist_override.background_applied || err == PNG_ERR_OUT_OF_MEM;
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
        return "This playlist can't be opened.\n\nCopy it to the SD card again.";
    }
    setvbuf(f, NULL, _IOFBF, PLAYLIST_READ_BUFFER);
    struct stat st;
    char *error = (fstat(fileno(f), &st) != 0) ? "This playlist can't be opened.\n\nCopy it to the SD card again."
        : (st.st_size > PLAYLIST_MAX_BYTES) ? "This playlist is too large.\n\nMake it shorter." : NULL;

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
        bool is_code = strncasecmp(line, GAME_DIRECTIVE, strlen(GAME_DIRECTIVE)) == 0;
        if (line[0] == '#' && !is_code) {
            playlist_parse_directive(menu, playlist_dir, line, &playlist->props, &playlist->query);
            continue;
        }
        int game = is_code ? library_index_find_code(line + strlen(GAME_DIRECTIVE)) : -1;
        if (is_code ? game < 0 : !file_has_extensions(line, n64_rom_extensions)) {
            continue;
        }

        // Leave room for the text entry that load_playlist puts on top.
        if (playlist->count == FOLDER_ENTRIES_MAX - 1) {
            error = "This playlist has too many games.\n\nMake it shorter.";
            break;
        }
        if (!browser_has_memory(playlist->count, playlist->count)) {
            error = PLAYLIST_NO_MEMORY;
            break;
        }
        char *path = is_code ? path_resolve(menu->storage_prefix, menu->storage_prefix, library_index_text(library_index_get(game)->path))
            : playlist_resolve_path(menu, playlist_dir, line);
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
        error = "This playlist can't be read.\n\nCopy it to the SD card again.";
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
            int j = random_number(i + 1);
            char *path = results->paths[i];
            results->paths[i] = results->paths[j];
            results->paths[j] = path;
        }
    }

    const int listed = menu->browser.entries;
    uint64_t audio_us = get_ticks_us();
    // Leave room for the text entry that load_playlist puts on top.
    for (int i = 0; i < results->count && menu->browser.entries < FOLDER_ENTRIES_MAX - 1; i++) {
        bool duplicate = false;
        for (int j = 0; j < listed && !duplicate; j++) {
            duplicate = (strcmp(menu->browser.list[j].path, results->paths[i]) == 0);
        }
        if (!duplicate && !browser_append_rom(menu, results->paths[i], capacity)) {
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
    browser_grid_leave(NULL, false);
    menu->browser.playlist = true;

    int capacity = 0;
    int count = playlist.count + (results ? results->count : 0) + 1;    // One for the text entry
    bool ok = browser_reserve_entry_capacity(menu, &capacity, count < FOLDER_ENTRIES_MAX ? count : FOLDER_ENTRIES_MAX);
    uint64_t audio_us = get_ticks_us();
    for (int i = 0; ok && i < playlist.count; i++) {
        ok = browser_append_rom(menu, playlist.paths[i], &capacity);
        free(playlist.paths[i]);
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

/** Whether the MP3 is there too. It is before the WAV64 in a sorted list. */
static bool has_mp3 (const entry_t *list, int index) {
    const char *name = list[index].name;
    const char *extension = strrchr(name, '.');
    size_t length = extension ? (size_t)(extension + 1 - name) : 0;
    if (length == 0 || strcasecmp(extension, ".wav64") != 0) {
        return false;
    }
    for (int i = index - 1; i >= 0 && strncasecmp(list[i].name, name, length) == 0; i--) {
        if (strcasecmp(list[i].name + length, "mp3") == 0) {
            return true;
        }
    }
    return false;
}

/** Drop all other files from the list. A song that is there in both formats stays only as MP3, where the player can skip. */
static void keep_folders_and (menu_t *menu, entry_type_t type) {
    if (menu->browser.entries > 0) {
        qsort(menu->browser.list, menu->browser.entries, sizeof(entry_t), compare_entry);
    }
    int kept = 0;
    for (int i = 0; i < menu->browser.entries; i++) {
        entry_t *entry = &menu->browser.list[i];
        if (entry->type == ENTRY_TYPE_DIR || entry->type == type) {
            menu->browser.list[kept] = *entry;
            kept += type != ENTRY_TYPE_MUSIC || !has_mp3(menu->browser.list, kept);
        }
    }
    menu->browser.entries = kept;
}

static void show_folder_error (menu_t *menu) {
    if (folder_list_had_no_memory()) {
        menu_show_error(menu, "There is not enough memory for this folder.\n\nMove some of its files to other folders.");
    } else if (!menu_show_damaged_folder(menu)) {
        menu_show_error(menu, "This folder can't be opened.\n\nIf that happens again, let a PC check the SD card for errors.");
    }
}

static bool load_directory (menu_t *menu) {
    browser_grid_leave(NULL, false);
    close_playlist(menu);
    browser_list_free(menu);

    if (!folder_list_read(path_get(menu->browser.directory), &menu->settings, &menu->browser.list, &menu->browser.names, &menu->browser.entries)) {
        return true;
    }
    if (picker_leaves_files_out(menu->browser.picker)) {
        keep_folders_and(menu, menu->browser.picker == BROWSER_PICKER_SONGS ? ENTRY_TYPE_MUSIC : ENTRY_TYPE_DIR);
    }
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
        // After the error, it is still selected.
        path_free(menu->browser.select_file);
        menu->browser.select_file = menu->browser.directory;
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
        menu_show_error(menu, "The SD card can't be read.\n\nOpen the playlist again.");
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
    pak_file_open(menu, path_get(path), NULL, MENU_MODE_BROWSER);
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

    if (!file_delete(path_get(path))) {
        menu->browser.valid = false;
        if (menu->browser.entry->type == ENTRY_TYPE_DIR) {
            menu_show_error(menu, "This folder can't be deleted.\n\nDelete what is in it first.");
        } else {
            menu_show_error(menu, "This file can't be deleted.\n\nIt may be write protected.");
        }
        path_free(menu->browser.select_file);
        menu->browser.select_file = path;
        return;
    }
    disk_library_forget();
    library_check_set_missing(path_get(path));
    game_check_forget();
    browser_grid_forget_missing();

    path_free(path);

    if (reload_directory(menu)) {
        menu->browser.valid = false;
        menu_show_card_error(menu);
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
    menu->settings.browser_random_mode = (int)(uintptr_t)arg;
    settings_save_soon();
}

static int get_random_mode_selection(menu_t *menu) {
    return menu->settings.browser_random_mode;
}

static component_context_menu_t random_mode_context_menu = {
    .get_default_selection = get_random_mode_selection,
    .list = {
        { .text = "Any game", .action = set_random_mode, .arg = (void *)RANDOM_FROM_ANY_GAME },
        { .text = "Never played", .action = set_random_mode, .arg = (void *)RANDOM_FROM_NEVER_PLAYED },
        { .text = "Hardly played", .action = set_random_mode, .arg = (void *)RANDOM_FROM_HARDLY_PLAYED },
        { .text = "Favorites", .action = set_random_mode, .arg = (void *)RANDOM_FROM_FAVORITES },
        { .text = "Surprise me", .action = set_random_mode, .arg = (void *)RANDOM_FROM_SURPRISE },
        COMPONENT_CONTEXT_MENU_LIST_END,
    }
};

static void toggle_favorite(menu_t *menu, void *arg) {
    char path[512];
    if (get_game_path(menu, menu->browser.selected, path, sizeof(path))) {
        favorites_toggle(menu, path);
    }
}

/** Returns NULL if the selected game has no manual. */
static path_t *find_manual (menu_t *menu, const char *rom_path) {
    const library_game_t *game = menu->browser.entry->game >= 0 ? library_index_get(menu->browser.entry->game) : NULL;
    char code[4] = "    ";
    uint8_t version;
    if (game) {
        memcpy(code, game->game_code, sizeof(code));
    } else {
        rom_info_read_code(rom_path, code, &version);
    }
    return manuals_find(rom_path, code);
}

static void read_manual (menu_t *menu, void *arg) {
    char path[512];
    if (get_game_path(menu, menu->browser.selected, path, sizeof(path))) {
        view_manual_viewer_open(menu, find_manual(menu, path));
    }
}

#define FILE_MENU_ROWS  (9)
static component_context_menu_t file_menu = {
    .row_selected = -1,
    .list = { [FILE_MENU_ROWS] = COMPONENT_CONTEXT_MENU_LIST_END },
};

static void add_row (const char *text, void (*action) (menu_t *, void *), component_context_menu_t *submenu) {
    int row = 0;
    while (file_menu.list[row].text) {
        row++;
    }
    file_menu.list[row].text = text;
    file_menu.list[row].action = action;
    file_menu.list[row].submenu = submenu;
}

static grid_file_t get_grid_path (void *arg, int index, char *path, size_t size) {
    menu_t *menu = arg;
    if (menu->browser.list[index].type != ENTRY_TYPE_DIR) {
        return get_game_path(menu, index, path, size) ? GRID_GAME : GRID_FILE;
    }
    char *folder = browser_entry_path(menu, index);
    snprintf(path, size, "%s", folder ? folder : "");
    free(folder);
    return folder ? GRID_FOLDER : GRID_FILE;
}

#define SYSTEM_LOOKS    (4)     // On the card, for a folder with games of several systems

/** Whether the card has a folder with pictures for the games of an emulator. */
static bool has_system_pictures (menu_t *menu, const char *ending) {
    path_t *path = path_init(menu->storage_prefix, MENU_DIR_METADATA);
    path_push(path, (char *)ending + 1);
    bool found = directory_exists(path_get(path));
    path_free(path);
    return found;
}

/** At least half of the entries have something to look at. The others are better in a list. */
bool view_browser_can_be_grid (menu_t *menu) {
    if (browser_picker_is_active(menu) || menu->browser.archive || browser_search_is_active()) {
        return false;
    }
    bool no_pack = cover_pack_is_gone();
    if (!can_be_grid.is_known || can_be_grid.no_pack != no_pack || can_be_grid.library != library_index_count()) {
        library_folders_t folders = { 0 };
        if (!no_pack && !menu->browser.playlist) {
            folders = library_index_find_folders(path_get(menu->browser.directory));
        }
        int fitting = 0, emulated = 0, pictures = 0;
        const char *system = "";
        int looks = 0;
        bool has_pictures = false;
        for (int i = 0; i < menu->browser.entries; i++) {
            const entry_t *entry = &menu->browser.list[i];
            if (entry->type == ENTRY_TYPE_DIR) {
                fitting += library_folders_have(&folders, entry->name);
            } else if (entry->type == ENTRY_TYPE_EMULATOR && !menu->browser.playlist) {
                const char *ending = strrchr(entry->name, '.');
                if (!has_pictures && looks < SYSTEM_LOOKS && strcasecmp(ending, system) != 0) {
                    system = ending;
                    looks++;
                    has_pictures = has_system_pictures(menu, ending);
                }
                emulated++;
            } else {
                fitting += browser_entry_is_game(entry);
                pictures += entry->type == ENTRY_TYPE_IMAGE;
            }
        }
        fitting += has_pictures || emulated < pictures ? emulated : pictures;
        free(folders.names);
        can_be_grid.is_known = true;
        can_be_grid.no_pack = no_pack;
        can_be_grid.library = library_index_count();
        can_be_grid.result = fitting > 0 && fitting * 2 >= menu->browser.entries;
    }
    return can_be_grid.result;
}

bool view_browser_is_grid (menu_t *menu) {
    return list_view_is_grid(menu) && view_browser_can_be_grid(menu);
}

/** The page of the selected game for an emulator. A Markdown file that is no Genesis game opens as text. */
static void open_emulated_game (menu_t *menu) {
    static const char *markdown[] = { "md", NULL };
    path_free(menu->load.emulated_path);
    menu->load.emulated_path = menu->browser.entry->path ? path_create(menu->browser.entry->path)
        : path_clone_push(menu->browser.directory, menu->browser.entry->name);
    menu->load.back_mode = MENU_MODE_BROWSER;
    bool is_text = file_has_extensions(path_get(menu->load.emulated_path), markdown)
        && genesis_header_check_file(path_get(menu->load.emulated_path)) == GENESIS_NOT_A_GAME;
    menu->next_mode = is_text ? MENU_MODE_TEXT_VIEWER : MENU_MODE_LOAD_EMULATOR;
}

/** A .bin file is anything. The list shows it as it is, and a Genesis game starts when it is opened. */
static bool is_genesis_bin (menu_t *menu) {
    static const char *bin[] = { "bin", NULL };
    if (!file_has_extensions(menu->browser.entry->name, bin)) {
        return false;
    }
    path_t *path = menu->browser.entry->path ? path_create(menu->browser.entry->path)
        : path_clone_push(menu->browser.directory, menu->browser.entry->name);
    bool is_game = genesis_header_check_file(path_get(path)) != GENESIS_NOT_A_GAME;
    path_free(path);
    return is_game;
}

/** What can be done with the selected file and the list it is in. */
static void open_file_menu (menu_t *menu) {
    for (int i = 0; i < FILE_MENU_ROWS; i++) {
        file_menu.list[i].text = NULL;
    }
    char path[512];
    bool is_folder = !menu->browser.archive && !menu->browser.playlist;
    if (menu->browser.archive) {
        add_row("Extract", extract_entry, NULL);
    } else if (!browser_picker_is_active(menu) && get_game_path(menu, menu->browser.selected, path, sizeof(path))) {
        add_row(favorites_has(menu, path) ? "Remove from favorites" : "Add to favorites", toggle_favorite, NULL);
        path_t *manual = find_manual(menu, path);
        if (manual) {
            add_row("Read the manual", read_manual, NULL);
            path_free(manual);
        }
    }
    add_row("Sort ▶", NULL, &sort_context_menu);
    if (!browser_picker_is_active(menu)) {
        add_row("L picks from ▶", NULL, &random_mode_context_menu);
        if (is_folder) {
            add_row("Start in this folder", set_default_directory, NULL);
            add_row("Delete...", ask_to_delete, NULL);
        }
    }
    add_row("File info", show_properties, NULL);
    ui_components_context_menu_init(&file_menu);
    ui_components_context_menu_show(&file_menu);
}

static bool grid_busy = false;

static bool has_picture (void *arg, int index) {
    const menu_t *menu = arg;
    const char *name = menu->browser.list[index].name;
    const char *ending = strrchr(name, '.');
    size_t length = ending ? (size_t)(ending - name) : strlen(name);
    for (int i = 0; i < menu->browser.entries; i++) {
        const char *other = menu->browser.list[i].name;
        if (strncasecmp(other, name, length) == 0 && strcasecmp(other + length, ".png") == 0) {
            return true;
        }
    }
    return false;
}

static int get_grid_game (void *arg, int index) {
    entry_t *entry = &((menu_t *)arg)->browser.list[index];
    return browser_entry_is_game(entry) ? entry->game : -1;
}

static browser_grid_list_t get_grid (menu_t *menu) {
    return (browser_grid_list_t) {
        .id = menu->browser.list, .count = menu->browser.entries, .selected = menu->browser.selected,
        .get_row = browser_entry_get_row, .get_path = get_grid_path, .get_game = get_grid_game,
        .has_picture = menu->browser.playlist ? NULL : has_picture, .arg = menu,
    };
}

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
        || menu->actions.lz_context || menu->actions.look;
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

#define PREPARE_FOLDER_US   (5000)
#define OPEN_FOLDER_US      (12000)
#define PREPARE_PAGE_BYTES  (256 * 1024)    // With less, the open list needs it more

static void prepare_page (menu_t *menu) {
    static const entry_t *selected = NULL;
    static uint32_t selected_at = 0;

    if (menu->next_mode != MENU_MODE_BROWSER) {
        if (menu->next_mode != MENU_MODE_LOAD_ROM) {
            view_load_rom_forget(menu);
        }
        folder_list_forget();
        return;
    }

    if (browser_search_is_active()) {
        char *rom = browser_search_get_selected_rom(menu);
        view_load_rom_prepare_selected(menu, rom, false);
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
    bool is_folder = entry && entry->type == ENTRY_TYPE_DIR && is_memory_expanded();
    if (!entry || (entry->type != ENTRY_TYPE_ROM && !is_folder) || grid_busy || playlist_override.background_step != BACKGROUND_IDLE
        || menu->safe_start || ui_components_background_is_busy() || ui_clock_ticks() - selected_at < PREPARE_PAGE_TICKS
        || actions_will_repeat() || !memory_is_free(PREPARE_PAGE_BYTES)) {
        return;
    }

    char *path = browser_entry_path(menu, menu->browser.selected);
    if (path) {
        if (is_folder && !browser_history_has(path)) {
            folder_list_prepare(path, &menu->settings, PREPARE_FOLDER_US);
        } else if (!is_folder && read_ahead_directory(path)) {
            view_load_rom_prepare(menu, path);
        }
        free(path);
    }
}

/** There are only folders at the top, so L looks in the whole library there. */
static bool rolls_library (menu_t *menu) {
    return library_index_count() > 0 && path_is_root(menu->browser.directory) && !browser_picker_is_active(menu)
        && !menu->browser.playlist && !menu->browser.archive;
}

/** The list stays on the screen until the folder is read, which takes 10 frames with 600 files. */
static void open_folder (menu_t *menu) {
    char *path = browser_entry_path(menu, menu->browser.selected);
    opening_folder = path && !browser_history_has(path) && !folder_list_prepare(path, &menu->settings, OPEN_FOLDER_US);
    free(path);
    if (!opening_folder && push_directory(menu, menu->browser.entry->name, false)) {
        menu->browser.valid = false;
        show_folder_error(menu);
    }
}

static void process (menu_t *menu) {
    if (opening_folder) {
        if (menu->actions.back) {
            opening_folder = false;
            sound_play_effect(SFX_EXIT);
        } else {
            open_folder(menu);
        }
        return;
    }

    if (ui_components_context_menu_process(menu, &file_menu) || library_roll_process(menu)) {
        return;
    }

    if (start_menu_process(menu)) {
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
    bool use_grid = view_browser_is_grid(menu);

    if (menu->browser.entries > 1) {
        bool moved = false;
        if (use_grid) {
            int selected = menu->browser.selected;
            moved_selection = browser_grid_move(menu, &selected, menu->browser.entries) || moved_selection;
            menu->browser.selected = selected;
            if (menu->actions.go_fast && (menu->actions.go_up || menu->actions.go_down)) {
                fast_scroll_at = ui_clock_ticks();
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

    if (menu->actions.look && view_browser_can_be_grid(menu)) {
        list_view_toggle(menu);
        sound_play_effect(SFX_SETTING);
        return;
    }

    if (menu->actions.lz_context && rolls_library(menu)) {
        library_roll_open(menu);
        return;
    }

    if (menu->actions.lz_context && menu->browser.entries > 1) {
        int next = random_game_choose(menu, menu->browser.entries, get_game_path, menu->browser.selected);
        if (next >= 0) {
            roll_start(menu, next, use_grid);
        }
    }

    // Let the playlist background have the PNG decoder before the thumbnails queue up.
    browser_grid_list_t grid = get_grid(menu);
    grid_busy = use_grid && browser_grid_prepare(menu, &grid, moved_selection || playlist_override.background_step != BACKGROUND_IDLE);

    // Fail-safe: in empty directories/playlists, allow A or B to go up one level.
    if (menu->browser.entries == 0 &&
        (menu->actions.enter || menu->actions.back) &&
        !browser_is_picker_root(menu) &&
        !path_is_root(menu->browser.directory)) {
        if (pop_directory(menu)) {
            menu->browser.valid = false;
            show_folder_error(menu);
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
                    menu_show_error(menu, "This archive can't be opened. It may be damaged.\n\nCopy it to the SD card again.");
                }
                break;
            case ENTRY_TYPE_PLAYLIST:
                open_playlist(menu, menu->browser.entry->name);
                break;
            case ENTRY_TYPE_ARCHIVED:
                menu->next_mode = MENU_MODE_EXTRACT_FILE;
                break;
            case ENTRY_TYPE_DIR:
                open_folder(menu);
                break;
            case ENTRY_TYPE_DISK:
                menu->load.back_mode = MENU_MODE_BROWSER;
                menu->next_mode = MENU_MODE_LOAD_DISK;
                break;
            case ENTRY_TYPE_EMULATOR:
                open_emulated_game(menu);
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
                    browser_grid_leave_to_game(&grid);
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
                } else if (is_genesis_bin(menu)) {
                    open_emulated_game(menu);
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
            show_folder_error(menu);
        }
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.options && menu->browser.picker == BROWSER_PICKER_START_FOLDER) {
        set_default_directory(menu, NULL);
        browser_close_picker(menu, MENU_MODE_SETTINGS_EDITOR);
        sound_play_effect(SFX_ENTER);
    } else if (menu->browser.picker == BROWSER_PICKER_SONGS) {
        return;
    } else if (menu->actions.options && menu->browser.entry) {
        open_file_menu(menu);
        sound_play_effect(SFX_SETTING);
    } else if (browser_picker_is_active(menu)) {
        return;     // A file is chosen for the settings, B goes back there
    } else if (menu->actions.settings) {
        start_menu_open(menu, view_browser_can_be_grid(menu));
    } else if ((!use_grid || menu->actions.go_fast) && menu->actions.go_right) {
        menu->next_mode = MENU_MODE_HISTORY;
        sound_play_effect(SFX_CURSOR);
    } else if ((!use_grid || menu->actions.go_fast) && menu->actions.go_left) {
        menu->next_mode = MENU_MODE_DISCOVER;
        sound_play_effect(SFX_CURSOR);
    }
}

/** Look into one file per frame, the selected one first, then those on the screen. Opening one takes too long while the list moves. */
static void find_old_songs (menu_t *menu) {
    static const char *extensions[] = { "wav64", NULL };
    static uint32_t pressed_at = 0;
    if (actions_any(menu)) {
        pressed_at = ui_clock_ticks();
    }
    if (ui_clock_ticks() - pressed_at < 20) {
        return;
    }
    int selected = menu->browser.selected;
    for (int i = 0; i <= 2 * LIST_ENTRIES; i++) {
        int index = selected + ((i & 1) ? (i + 1) / 2 : -i / 2);
        entry_t *entry = index >= 0 && index < menu->browser.entries ? &menu->browser.list[index] : NULL;
        if (entry && !entry->looked_up && entry->type == ENTRY_TYPE_MUSIC && file_has_extensions(entry->name, extensions)) {
            char *path = browser_entry_path(menu, index);
            entry->is_old = path && wav64_file_is_old(path);
            entry->looked_up = true;
            free(path);
            return;
        }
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
        case ENTRY_TYPE_MUSIC: return "A: Play | ";
        case ENTRY_TYPE_ROM_CHEAT:
        case ENTRY_TYPE_ROM_PATCH:
        case ENTRY_TYPE_SAVE:
        case ENTRY_TYPE_OTHER: return "A: Info | ";
        default: return "A: Open | ";
    }
}

static const char *get_empty_text (menu_t *menu) {
    if (menu->browser.picker == BROWSER_PICKER_START_FOLDER) {
        return "There are no folders in here.";
    }
    if (browser_is_picker_root(menu)) {
        return menu->browser.picker != BROWSER_PICKER_SCREENSAVER_LOGO ? "There are no songs yet.\n\nCopy MP3 files to /menu/music on a PC."
            : "There are no pictures yet.\n\nCopy PNG files to /menu/screensavers on a PC.";
    }
    if (menu->browser.playlist) {
        char found[32];
        return library_check_get_progress(found, sizeof(found)) ? "The menu is still looking at your games.\n\nOpen this playlist again in a moment."
            : menu->safe_start && library_index_count() == 0 ? SAFE_START_NO_LIST
            : library_check_why_empty() ? library_check_why_empty()
            : "None of the games in this playlist are on the SD card.";
    }
    if (path_is_root(menu->browser.directory) && !browser_picker_is_active(menu)) {
        return "There are no games on the SD card yet.\n\nCopy them to it on a PC, in any folder you like.";
    }
    return "Nothing here.";
}

static void draw_actions (menu_t *menu) {
    int entry_style = menu->browser.entries == 0 ? STL_GRAY : STL_DEFAULT;
    if (browser_picker_is_active(menu)) {
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "%s\nB: Back",
            !menu->browser.entry ? "" : menu->browser.entry->type == ENTRY_TYPE_DIR ? "A: Open"
                : menu->browser.picker == BROWSER_PICKER_SONGS ? "A: Play" : "A: Choose");
        if (menu->browser.picker == BROWSER_PICKER_SONGS) {
            return;
        }
        if (menu->browser.picker == BROWSER_PICKER_START_FOLDER) {
            ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "\nR: Start here");
            return;
        }
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "\n^%02XR: Options^00", entry_style);
        return;
    }
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "%sC◀ ▶: Tabs\n"
        "^%02XB: Back^00 | ^%02XL: Random^00",
        get_open_text(menu),
        path_is_root(menu->browser.directory) ? STL_GRAY : STL_DEFAULT,
        rolls_library(menu) || has_games(menu) ? STL_DEFAULT : STL_GRAY
    );
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_RIGHT, VALIGN_TOP,
        "Start: Search, settings\n"
        "%s^%02XR: Options^00",
        view_browser_can_be_grid(menu) ? list_view_hint(menu) : "", entry_style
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

    bool use_grid = view_browser_is_grid(menu);
    if (!browser_search_is_active()) {
        look_begin_screen(use_grid ? LOOK_GRID : LOOK_LIST);
        if (!use_grid && menu->browser.entry && menu->browser.entry->type == ENTRY_TYPE_DIR) {
            char *path = browser_entry_path(menu, menu->browser.selected);
            look_set_folder(path_get(menu->browser.directory), menu->browser.entry->name, path ? folder_list_get_count(path) : -1);
            free(path);
        }
    }
    ui_components_background_draw();

    if (browser_picker_is_active(menu)) {
        static char folder[48];
        static const char *title;
        title = menu->browser.picker == BROWSER_PICKER_SONGS ? "Music"
            : menu->browser.picker == BROWSER_PICKER_MENU_BGM ? "Music file" : "Screensaver logo";
        if (menu->browser.picker == BROWSER_PICKER_START_FOLDER) {
            bool is_top = path_is_root(menu->browser.directory);
            snprintf(folder, sizeof(folder), "Start in %s", is_top ? "the top folder" : path_last_get(menu->browser.directory));
            title = folder;
        }
        if (look_is_active()) {
            look_draw_tabs(&title, 1, 0);
        } else {
            canvas_line(STL_YELLOW, ALIGN_LEFT, VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL, VISIBLE_AREA_Y0 + 1, VISIBLE_AREA_WIDTH / 2, title, NULL);
        }
    } else {
        ui_components_tabs_common_draw(0);
    }

    ui_components_layout_draw_tabbed();

    if (browser_search_is_active()) {
        browser_search_draw(menu);
    }

    if (!browser_search_is_active() && use_grid) {
        browser_grid_list_t grid = get_grid(menu);
        browser_grid_draw(&grid);
        draw_letter(menu, look_is_screen(LOOK_GRID) ? 0 : 24);     // Below the name
    } else if (!browser_search_is_active()) {
        if (menu->browser.entries == 0) {
            ui_components_list_draw_empty(get_empty_text(menu));
        }
        ui_components_list_draw(0, menu->browser.entries, menu->browser.selected, browser_entry_get_row, menu);
        draw_letter(menu, 0);
    }

    if (browser_search_is_active()) {
        browser_search_draw_actions();
    } else {
        draw_actions(menu);
    }
    ui_components_actions_bar_clock_draw(menu->current_time);

    if (!browser_search_is_active()) {
        ui_components_context_menu_draw(&file_menu);
        library_roll_draw();
        start_menu_draw();
    }

    if (confirm_delete && menu->browser.entry) {
        ui_components_messagebox_draw("Delete %s?\n\nA: Delete   B: Cancel", menu->browser.entry->name);
    }

    if (smart_scan) {
        ui_components_loader_draw(0.0f, "Looking for games...");
    }

    canvas_show();
}

void view_browser_open_search (menu_t *menu, void *arg) {
    if (menu->mode == MENU_MODE_BROWSER) {
        browser_search_open(menu, MENU_MODE_BROWSER);
        return;
    }
    open_search = true;
    search_opened_from = menu->mode;
    menu->next_mode = MENU_MODE_BROWSER;
}

void view_browser_init (menu_t *menu) {
    opening_folder = false;
    if (playlist_override.background_applied && !ui_components_background_is_temporary()) {
        playlist_override.background_step = BACKGROUND_TRY_CACHE;   // The background picker was open, or there was too little memory
    }
    if (!menu->browser.valid) {
        browser_history_clear();
        if (load_directory(menu)) {
            path_free(menu->browser.directory);
            menu->browser.directory = path_init(menu->storage_prefix, "");
            menu_show_card_error(menu);
        } else {
            menu->browser.valid = true;
        }
    }

    if (menu->browser.select_file) {
        if (select_file(menu, menu->browser.select_file)) {
            menu->browser.valid = false;
            menu_show_card_error(menu);
        }
        path_free(menu->browser.select_file);
        menu->browser.select_file = NULL;
    }

    if (menu->browser.reload) {
        menu->browser.reload = false;
        if (reload_directory(menu)) {
            menu_show_card_error(menu);
            menu->browser.valid = false;
        }
    }

    if (open_search) {
        open_search = false;
        browser_search_open(menu, search_opened_from);
    }
}

void view_browser_display (menu_t *menu, surface_t *display) {
    if (confirm_delete || smart_scan) {
        screensaver_keep_awake();
    }
    if (ui_components_background_save_failed()) {
        menu_show_error(menu, "The change of the background couldn't be saved.\n\nThe SD card may be full. If it is not, let a PC check it for errors.");
    }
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
    if (menu->browser.picker == BROWSER_PICKER_MENU_BGM || menu->browser.picker == BROWSER_PICKER_SONGS) {
        find_old_songs(menu);
    }

    draw(menu, display);
    if (browser_search_is_active() && menu_is_tab(menu->next_mode) && menu->next_mode != MENU_MODE_BROWSER) {
        browser_search_close();
    }
    browser_apply_playlist_overrides_deferred(menu);
    prepare_page(menu);
    if (menu->next_mode != MENU_MODE_BROWSER) {
        browser_grid_list_t grid = get_grid(menu);
        if (view_browser_is_grid(menu) || !menu_is_tab(menu->next_mode) || !is_memory_expanded()) {
            browser_grid_leave(view_browser_is_grid(menu) ? &grid : NULL, menu->next_mode == MENU_MODE_LOAD_ROM);
        }
    }
}
