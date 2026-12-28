/**
 * @file browser_search.c
 * @brief Search for a game on the whole card, or for a file in a folder
 * @ingroup menu
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <libdragon.h>

#include "actions.h"
#include "browser_entry.h"
#include "browser_grid.h"
#include "browser_search.h"
#include "discover_shelves.h"
#include "fonts.h"
#include "game_name.h"
#include "game_type.h"
#include "library_check.h"
#include "library_index.h"
#include "look.h"
#include "name_match.h"
#include "sound.h"
#include "time_text.h"
#include "ui_clock.h"
#include "ui_components.h"
#include "ui_components/constants.h"
#include "utils/fs.h"
#include "views/views.h"

#define SEARCH_US       (4000)      // Per frame
#define DOUBLE_TICKS    (12)
#define KEY_ROWS        (3)
#define KEY_COLUMNS     (12)
#define KEY_WIDTH       (44)
#define KEY_HEIGHT      (22)
#define TEXT_X          (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL)
#define TEXT_WIDTH      (VISIBLE_AREA_WIDTH - (2 * TEXT_MARGIN_HORIZONTAL))
#define QUERY_Y         (VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS + 3)
#define KEYS_Y          (QUERY_Y + 24)
#define KEYS_X          (TEXT_X + 14)
#define LINE_Y          (KEYS_Y + (KEY_ROWS * KEY_HEIGHT) + 3)

// Spaces and punctuation don't matter to a search, so there are no keys for them.
static const char keys[KEY_ROWS][KEY_COLUMNS + 1] = { "ABCDEFGHIJKL", "MNOPQRSTUVWX", "YZ0123456789" };

static bool search_active = false;
static bool in_results = false;
static bool was_typed = false;          // The last search was for one more letter
static char query[24];
static uint32_t left_at = 0;            // When the only game was selected, 0 if it was not
static uint64_t next_keys = 0;          // Which letters lead to a game, see name_match_key()

/** A search takes a few frames in a large library. The last results stay until it is done. */
static uint8_t *ranks = NULL;           // Of a game, by its number. The files of the folder follow. NULL if no search runs.
static int ranked_games = 0;
static int ranked_entries = 0;
static int next_candidate = 0;
static uint64_t found_keys = 0;
static int next_selected = 0;
static bool keeps_selected = false;     // The search is for the same letters again
static int missing_count = 0;           // Of the library, when the search started
static menu_mode_t return_mode = MENU_MODE_BROWSER;
static int key_row = 0;
static int key_column = 0;

/** A game the player knows: played, or a favorite. */
typedef struct {
    int game;
    bool only_tried;
    int64_t last_played;
} known_game_t;

static uint16_t *sorted_games = NULL;   // The library from A to Z
static int sorted_count = 0;
static enum __attribute__((packed)) { FILE_UNKNOWN, FILE_LIKE_TITLE, FILE_DIFFERENT } *file_names = NULL;     // Of each game of the library
static known_game_t *known_games = NULL;    // The one played last comes first, those only tried at the end
static int known_count = 0;
static int *results = NULL;             // A game of the library, or -1 - index for a file of the open folder
static int result_count = 0;
static int selected = 0;


typedef struct {
    uint64_t start;     // Of the title, in lower case. Most games differ there.
    int game;
} sort_item_t;

static int compare_games(const void *a, const void *b) {
    const sort_item_t *left = a;
    const sort_item_t *right = b;
    if (left->start != right->start) {
        return left->start < right->start ? -1 : 1;
    }
    const library_game_t *lhs = library_index_get(left->game);
    const library_game_t *rhs = library_index_get(right->game);
    int order = strcasecmp(name_skip_article(library_index_text(lhs->title)), name_skip_article(library_index_text(rhs->title)));
    if (order != 0) {
        return order;
    }
    // The version to suggest comes first.
    bool lhs_best = lhs->best == left->game;
    bool rhs_best = rhs->best == right->game;
    return lhs_best != rhs_best ? rhs_best - lhs_best : strcasecmp(library_index_text(lhs->path), library_index_text(rhs->path));
}

static bool sort_library(void) {
    int count = library_index_count();
    if (sorted_count == count) {
        return count > 0;
    }
    free(sorted_games);
    free(file_names);
    sort_item_t *items = malloc(count * sizeof(*items));
    sorted_games = malloc(count * sizeof(*sorted_games));
    file_names = calloc(count, sizeof(*file_names));
    if (!items || !sorted_games || !file_names) {
        free(items);
        free(sorted_games);
        free(file_names);
        sorted_games = NULL;
        file_names = NULL;
        sorted_count = 0;
        return false;
    }
    for (int i = 0; i < count; i++) {
        const char *title = name_skip_article(library_index_text(library_index_get(i)->title));
        items[i] = (sort_item_t) { .game = i };
        for (size_t c = 0; c < sizeof(items[i].start); c++) {
            items[i].start = (items[i].start << 8) | (uint8_t)tolower((unsigned char)*title);
            title += *title != '\0';
        }
    }
    qsort(items, count, sizeof(*items), compare_games);
    for (int i = 0; i < count; i++) {
        sorted_games[i] = items[i].game;
    }
    free(items);
    sorted_count = count;
    return true;
}

static int compare_known(const void *a, const void *b) {
    const known_game_t *lhs = a;
    const known_game_t *rhs = b;
    if (lhs->only_tried != rhs->only_tried) {
        return lhs->only_tried - rhs->only_tried;
    }
    return lhs->last_played != rhs->last_played ? (lhs->last_played < rhs->last_played ? 1 : -1) : lhs->game - rhs->game;
}

static void find_known_games(const menu_t *menu) {
    free(known_games);
    known_count = 0;
    known_games = malloc((menu->playtime.count + FAVORITES_COUNT) * sizeof(*known_games));
    if (!known_games) {
        return;
    }
    for (uint32_t i = 0; i < menu->playtime.count; i++) {
        const playtime_entry_t *entry = &menu->playtime.entries[i];
        int game = entry->path ? discover_find_game(entry->path, entry->game_id) : -1;
        if (game >= 0) {
            known_games[known_count++] = (known_game_t) {
                .game = game, .only_tried = entry->total_seconds < DISCOVER_PLAYED_SECONDS, .last_played = entry->last_played,
            };
        }
    }
    for (int i = 0; i < FAVORITES_COUNT; i++) {
        const bookkeeping_item_t *item = &menu->bookkeeping.favorite_items[i];
        bool used = item->bookkeeping_type != BOOKKEEPING_TYPE_EMPTY && path_has_value(item->primary_path);
        int game = used ? discover_find_game(path_get(item->primary_path), item->game_id) : -1;
        if (game >= 0) {
            known_games[known_count++] = (known_game_t) { .game = game };
        }
    }
    qsort(known_games, known_count, sizeof(*known_games), compare_known);
}

static bool searches_library(const menu_t *menu) {
    return library_index_count() > 0 && menu->browser.picker == BROWSER_PICKER_NONE && !menu->browser.archive;
}

/** Get a file name without its extension and what is in brackets. Those are in hundreds of names. */
static void get_file_name(const char *name, bool is_folder, char *text, size_t size) {
    size_t length = strcspn(name, "([");
    const char *extension = is_folder ? NULL : strrchr(name, '.');
    if (extension && extension > name && (size_t)(extension - name) < length) {
        length = extension - name;
    }
    length = length > 0 ? length : strlen(name);
    length = length < size ? length : size - 1;
    memcpy(text, name, length);
    text[length] = '\0';
}

static name_match_t match_file(const char *name, bool is_folder) {
    char text[GAME_NAME_LENGTH];
    get_file_name(name, is_folder, text, sizeof(text));
    return name_match(text, query, &found_keys);
}

/** The first letter of the region is in the last one of the game code. */
static bool is_from_this_region(const library_game_t *game) {
    char region = game->game_code[3];
    return region == 'A' || (get_tv_type() == TV_PAL ? strchr("DFHIPSUWXYZ", region) != NULL && region : region == 'E');
}

/** How well a game matches, 0 if it does not. Even if the name starts with the query. */
static uint8_t rank_game(int game, bool even_if_missing) {
    const library_game_t *info = library_index_get(game);
    if (library_check_is_missing(game) && !even_if_missing) {
        return 0;
    }
    const char *title = library_index_text(info->title);
    const char *file = file_basename((char *)library_index_text(info->path));
    name_match_t match = name_match(title, query, &found_keys);
    if (file_names[game] == FILE_UNKNOWN) {
        char text[GAME_NAME_LENGTH];
        get_file_name(file, false, text, sizeof(text));
        file_names[game] = name_is_same(title, text) ? FILE_LIKE_TITLE : FILE_DIFFERENT;
    }
    if (file_names[game] == FILE_DIFFERENT) {
        // Also if the title matches, for the letters that can follow.
        name_match_t file_match = match_file(file, false);
        match = match != NAME_NO_MATCH ? match : file_match;
    }
    if (match == NAME_NO_MATCH || !query[0]) {
        return match;
    }
    // Games of another region: the version to suggest first.
    return match + (is_from_this_region(info) ? 4 : info->best == game ? 2 : 0);
}
#define RANK_MAX    (NAME_MATCH_START + 4)

static bool is_key_lit(int row, int column) {
    return next_keys & name_match_key(keys[row][column]);
}

/** The key in a row that is closest to a column, or -1. */
static int find_key(int row, int column) {
    for (int distance = 0; distance < KEY_COLUMNS; distance++) {
        if (column - distance >= 0 && is_key_lit(row, column - distance)) {
            return column - distance;
        }
        if (column + distance < KEY_COLUMNS && is_key_lit(row, column + distance)) {
            return column + distance;
        }
    }
    return -1;
}

/** Move the cursor up or down to a letter that leads somewhere. Returns false if there is none. */
static bool move_to_row(int step) {
    for (int row = key_row + step; row >= 0 && row < KEY_ROWS; row += step) {
        int column = find_key(row, key_column);
        if (column >= 0) {
            key_row = row;
            key_column = column;
            return true;
        }
    }
    return false;
}

static void leave_dead_key(void) {
    int column = find_key(key_row, key_column);
    if (column >= 0) {
        key_column = column;
    } else if (!move_to_row(1)) {
        move_to_row(-1);
    }
}

/** Whether only one game is left, perhaps in several versions. */
static bool is_one_game(void) {
    for (int i = 1; i < result_count; i++) {
        if (results[0] < 0 || results[i] < 0 || library_index_get(results[i])->best != library_index_get(results[0])->best) {
            return false;
        }
    }
    return result_count > 0;
}

/** Sort by rank, the games the player knows first. */
static void show_results(void) {
    int candidates = ranked_games + ranked_entries;
    bool keeps = keeps_selected && in_results && selected < result_count;
    int kept = keeps ? results[selected] : 0;
    if (keeps && kept >= 0 && kept < ranked_games) {
        ranks[kept] = rank_game(kept, true);    // Even if it is gone from the card, or A could open the next one
    }
    free(results);
    result_count = 0;
    results = malloc((candidates + 1) * sizeof(*results));
    for (int i = 0; results && i < 2 * known_count && ranked_games > 0 && query[0]; i++) {
        // Those that start with the query, then the others.
        int game = known_games[i % known_count].game;
        bool at_start = ranks[game] % 2 == NAME_MATCH_START % 2;
        if (ranks[game] && (at_start || i >= known_count)) {
            results[result_count++] = game;
            ranks[game] = 0;
        }
    }
    for (int rank = RANK_MAX; results && rank > 0; rank--) {
        for (int i = 0; i < candidates; i++) {
            int candidate = i < ranked_games ? sorted_games[i] : i;
            if (ranks[candidate] == rank) {
                results[result_count++] = i < ranked_games ? candidate : -1 - (i - ranked_games);
            }
        }
    }
    free(ranks);
    ranks = NULL;
    selected = next_selected < result_count ? next_selected : result_count > 0 ? result_count - 1 : 0;
    for (int i = 0; keeps && i < result_count; i++) {
        selected = results[i] == kept ? i : selected;
    }
    left_at = !in_results && was_typed && is_one_game() ? ui_clock_ticks() : 0;
    in_results = result_count > 0 && (in_results || left_at);
    was_typed = false;
    next_keys = found_keys;
    leave_dead_key();
}

/** Look for everything that matches, and select a row then. */
static void start_search(menu_t *menu, int row) {
    ranked_games = searches_library(menu) && sort_library() ? library_index_count() : 0;
    ranked_entries = menu->browser.entries;
    next_candidate = 0;
    found_keys = 0;
    next_selected = row;
    keeps_selected = false;
    missing_count = library_check_missing_count();
    free(ranks);
    ranks = malloc(ranked_games + ranked_entries + 1);
    if (!ranks) {
        result_count = 0;
    }
}

/** Go on with the search for a few milliseconds, or to the end. */
static void continue_search(menu_t *menu, bool to_the_end) {
    uint64_t start = get_ticks_us();
    if (missing_count != library_check_missing_count() || ranked_entries != menu->browser.entries) {
        start_search(menu, ranks ? next_selected : selected);
        keeps_selected = true;
    }
    while (ranks && (to_the_end || get_ticks_us() - start < SEARCH_US)) {
        int end = next_candidate + 16;
        for (; next_candidate < end && next_candidate < ranked_games + ranked_entries; next_candidate++) {
            if (next_candidate < ranked_games) {
                ranks[next_candidate] = rank_game(next_candidate, false);
                continue;
            }
            // The library has the other games. Folders and files only show up once there is something to look for.
            entry_t *entry = &menu->browser.list[next_candidate - ranked_games];
            bool is_game = browser_entry_is_game(entry);
            bool in_library = ranked_games > 0 && is_game && browser_entry_is_in_library(menu, entry);
            uint8_t rank = in_library ? 0 : match_file(entry->name, entry->type == ENTRY_TYPE_DIR);
            ranks[next_candidate] = ranked_games > 0 && !is_game && !query[0] ? 0 : rank;
        }
        if (next_candidate == ranked_games + ranked_entries) {
            show_results();
        }
    }
}

bool browser_search_is_active(void) {
    return search_active;
}

void browser_search_close(void) {
    search_active = false;
    free(results);
    results = NULL;
    result_count = 0;
    free(known_games);
    known_games = NULL;
    known_count = 0;
    free(ranks);
    ranks = NULL;
}

/** Back to the tab it was opened from. The browser closes it then, after drawing it once more. */
static void leave(menu_t *menu) {
    if (return_mode == MENU_MODE_BROWSER) {
        browser_search_close();
    } else {
        menu->next_mode = return_mode;
    }
}

void browser_search_open(menu_t *menu, menu_mode_t opened_from) {
    browser_grid_leave(NULL, false);
    search_active = true;
    return_mode = opened_from;
    in_results = false;
    was_typed = false;
    query[0] = '\0';
    key_row = 0;
    key_column = 0;
    if (searches_library(menu)) {
        find_known_games(menu);
    }
    start_search(menu, 0);
}

char *browser_search_get_selected_rom(menu_t *menu) {
    if (!in_results || selected >= result_count || results[selected] < 0 || library_index_get(results[selected])->is_disk) {
        return NULL;
    }
    path_t *path = path_init(menu->storage_prefix, "/");
    path_push(path, library_index_text(library_index_get(results[selected])->path));
    char *rom = strdup(path_get(path));
    path_free(path);
    return rom;
}

/** Returns false if the browser has to open its selected file. */
static bool open_result(menu_t *menu) {
    if (results[selected] >= 0) {
        discover_open_game(menu, results[selected]);
        if (library_check_is_missing(results[selected])) {
            start_search(menu, selected);   // The player was told, so it can go
        }
        return true;
    }
    menu->browser.selected = -1 - results[selected];
    menu->browser.entry = &menu->browser.list[menu->browser.selected];
    browser_search_close();
    return false;
}

static void process_keyboard(menu_t *menu);

static bool process_results(menu_t *menu) {
    int steps = menu->actions.go_fast ? 10 : 1;
    if (menu->actions.enter && left_at && ui_clock_ticks() - left_at < DOUBLE_TICKS) {
        return true;        // The second one of a double letter
    }
    if (menu->actions.enter) {
        return open_result(menu);
    }
    if (menu->actions.back || menu->actions.options || (menu->actions.go_up && selected == 0)
        || (menu->actions.go_down && result_count == 1)) {
        in_results = false;
        sound_play_effect(menu->actions.back ? SFX_EXIT : SFX_CURSOR);
    } else if (menu->actions.go_left || menu->actions.go_right) {
        in_results = false;     // To type on, after the only game was selected
        process_keyboard(menu);
    } else if (menu->actions.go_up) {
        selected = selected > steps ? selected - steps : 0;
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.go_down && selected < result_count - 1) {
        selected = selected + steps < result_count ? selected + steps : result_count - 1;
        sound_play_effect(SFX_CURSOR);
    }
    return true;
}

static void process_keyboard(menu_t *menu) {
    size_t length = strlen(query);
    bool can_type = is_key_lit(key_row, key_column) && length + 1 < sizeof(query);
    if (menu->actions.enter && can_type) {
        query[length] = keys[key_row][key_column];
        query[length + 1] = '\0';
        was_typed = true;
        start_search(menu, 0);
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.back) {
        if (length > 0) {
            query[length - 1] = '\0';
            was_typed = false;
            start_search(menu, 0);
        } else {
            leave(menu);
        }
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.enter || menu->actions.options || (menu->actions.go_down && !move_to_row(1))) {
        if (result_count > 0) {
            in_results = true;
            sound_play_effect(SFX_CURSOR);
        }
    } else if (menu->actions.go_down || (menu->actions.go_up && move_to_row(-1))) {
        sound_play_effect(SFX_CURSOR);
    } else if ((menu->actions.go_left || menu->actions.go_right) && can_type) {
        do {
            key_column = (key_column + (menu->actions.go_right ? 1 : KEY_COLUMNS - 1)) % KEY_COLUMNS;
        } while (!is_key_lit(key_row, key_column));
        sound_play_effect(SFX_CURSOR);
    }
}

bool browser_search_process(menu_t *menu) {
    if (!search_active) {
        return false;
    }
    bool was_in_results = in_results && selected < result_count;
    int shown = was_in_results ? results[selected] : 0;
    continue_search(menu, actions_any(menu));
    if (menu->actions.settings) {
        leave(menu);
        sound_play_effect(SFX_EXIT);
    } else if (was_in_results && (!in_results || results[selected] != shown)) {
        return true;    // The button was for a game that isn't selected any more
    } else if (in_results) {
        return process_results(menu);
    } else {
        process_keyboard(menu);
    }
    return true;
}

static void get_row(void *arg, int index, list_row_t *row) {
    menu_t *menu = arg;
    if (results[index] < 0) {
        browser_entry_get_row(menu, -1 - results[index], row);
        game_type_add_system(menu->browser.list[-1 - results[index]].name, row->note, sizeof(row->note));
        return;
    }
    const library_game_t *game = library_index_get(results[index]);
    const char *path = library_index_text(game->path);
    char full_path[512];
    snprintf(full_path, sizeof(full_path), "%s%s", menu->storage_prefix, path);
    playtime_entry_t *playtime = playtime_get_if_cached(&menu->playtime, full_path);
    snprintf(row->text, sizeof(row->text), "%s", library_index_text(game->title));
    game_name_get_version(file_basename((char *)path), row->note, sizeof(row->note));
    library_index_tell_apart(results[index], false, row->note, sizeof(row->note));
    time_text_days_ago(playtime ? playtime->last_played : 0, menu->current_time, row->detail, sizeof(row->detail));
}

static void draw_text(menu_font_style_t style, rdpq_align_t align, int y, const char *text) {
    canvas_text(&(rdpq_textparms_t) {
        .style_id = style, .width = TEXT_WIDTH, .height = 24, .align = align, .disable_aa_fix = true,
    }, TEXT_X, y, text, strlen(text));
}

static void draw_keyboard(void) {
    static int16_t columns[KEY_COLUMNS + 1];
    char text[KEY_ROWS * KEY_COLUMNS * 5 + 1];
    int length = 0;
    for (int row = 0; row < KEY_ROWS; row++) {
        for (int i = 0; i < KEY_COLUMNS; i++) {
            columns[i] = (i + 1) * KEY_WIDTH;
            length += snprintf(&text[length], sizeof(text) - length, "^%02X%c%c",
                !in_results && is_key_lit(row, i) ? STL_DEFAULT : STL_GRAY, keys[row][i], i + 1 < KEY_COLUMNS ? '\t' : '\n');
        }
    }
    columns[KEY_COLUMNS - 1] = 0;

    bool is_marked = !in_results && is_key_lit(key_row, key_column);
    bool has_bar = is_marked && look_has_selection();
    if (is_marked && !has_bar) {
        int x = KEYS_X + (key_column * KEY_WIDTH);
        int y = KEYS_Y + (key_row * KEY_HEIGHT);
        ui_components_box_draw(x - 14, y - 2, x + 23, y + KEY_HEIGHT - 2, ui_components_list_bar_color(true));
    }
    canvas_text(&(rdpq_textparms_t) {
        .height = DISPLAY_HEIGHT, .tabstops = columns,
        .line_spacing = KEY_HEIGHT - 18, .disable_aa_fix = true,
    }, KEYS_X, KEYS_Y, text, length - 1);

    if (has_bar) {
        // It covers the key, which comes again in the color for it.
        float x = KEYS_X + (key_column * KEY_WIDTH);
        float y = KEYS_Y + (key_row * KEY_HEIGHT);
        look_draw_selection((area_t) { x - 14, y - 2, x + 23, y + KEY_HEIGHT - 2 });
        canvas_text(&(rdpq_textparms_t) {
            .style_id = look_dialog_selected_style(), .width = KEY_WIDTH, .height = KEY_HEIGHT, .disable_aa_fix = true,
        }, x, y, &keys[key_row][key_column], 1);
    }
}

void browser_search_draw(menu_t *menu) {
    char text[48];
    look_draw_query(query);
    if (query[0]) {
        snprintf(text, sizeof(text), "%s_", query);
        draw_text(STL_YELLOW, ALIGN_LEFT, QUERY_Y, text);
    } else {
        draw_text(STL_GRAY, ALIGN_LEFT, QUERY_Y, searches_library(menu) ? "Search all games" : "Search this folder");
    }
    snprintf(text, sizeof(text), !results ? "" : result_count == 0 ? "Nothing found" : query[0] ? "%d found" : searches_library(menu) ? "%d games" : "%d", result_count);
    draw_text(result_count > 0 ? STL_GRAY : STL_ORANGE, ALIGN_RIGHT, QUERY_Y, text);

    draw_keyboard();
    ui_components_box_draw(VISIBLE_AREA_X0, LINE_Y, VISIBLE_AREA_X1, LINE_Y + 2, ui_components_get_highlight_color());
    ui_components_list_draw(LINE_Y + 2, result_count, in_results ? selected : -1, get_row, menu);
}

void browser_search_draw_actions(void) {
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "%s\n%s",
        in_results ? "A: Open" : is_key_lit(key_row, key_column) ? "A: Type" : result_count > 0 ? "A: Games found" : "",
        in_results ? "B: Keyboard" : query[0] ? "B: Delete" : "B: Close"
    );
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_RIGHT, VALIGN_TOP,
        "Start: Close\n%s",
        in_results ? "" : result_count > 0 ? "R: Games found" : ""
    );
}
