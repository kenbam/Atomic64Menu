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

#include "browser_entry.h"
#include "browser_search.h"
#include "fonts.h"
#include "game_name.h"
#include "library_index.h"
#include "look.h"
#include "name_match.h"
#include "sound.h"
#include "ui_components.h"
#include "ui_components/constants.h"
#include "utils/fs.h"
#include "views/views.h"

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
static char query[24];
static menu_mode_t return_mode = MENU_MODE_BROWSER;
static int key_row = 0;
static int key_column = 0;

static uint16_t *sorted_games = NULL;   // The library from A to Z
static int *results = NULL;             // A game of the library, or -1 - index for a file of the open folder
static int result_count = 0;
static int selected = 0;


static int compare_games(const void *a, const void *b) {
    const library_game_t *lhs = library_index_get(*(const uint16_t *)a);
    const library_game_t *rhs = library_index_get(*(const uint16_t *)b);
    int order = strcasecmp(name_skip_article(library_index_text(lhs->title)), name_skip_article(library_index_text(rhs->title)));
    if (order != 0) {
        return order;
    }
    // The version to suggest comes first.
    bool lhs_best = lhs->best == *(const uint16_t *)a;
    bool rhs_best = rhs->best == *(const uint16_t *)b;
    return lhs_best != rhs_best ? rhs_best - lhs_best : strcasecmp(library_index_text(lhs->path), library_index_text(rhs->path));
}

static bool sort_library(void) {
    if (!sorted_games && library_index_count() > 0) {
        sorted_games = malloc(library_index_count() * sizeof(*sorted_games));
        if (sorted_games) {
            for (int i = 0; i < library_index_count(); i++) {
                sorted_games[i] = i;
            }
            qsort(sorted_games, library_index_count(), sizeof(*sorted_games), compare_games);
        }
    }
    return sorted_games != NULL;
}

static bool searches_library(const menu_t *menu) {
    return library_index_count() > 0 && menu->browser.picker == BROWSER_PICKER_NONE && !menu->browser.archive;
}

static name_match_t match_game(int game) {
    const library_game_t *info = library_index_get(game);
    name_match_t match = name_match(library_index_text(info->title), query);
    return match != NAME_NO_MATCH ? match : name_match(file_basename((char *)library_index_text(info->path)), query);
}

/** Find everything that matches, the names that start like the query first. */
static void find_results(menu_t *menu) {
    int games = searches_library(menu) && sort_library() ? library_index_count() : 0;
    int candidates = games + menu->browser.entries;
    free(results);
    results = malloc((candidates + 1) * sizeof(*results));
    uint8_t *matches = malloc(candidates + 1);
    result_count = 0;
    selected = 0;
    if (!results || !matches) {
        free(matches);
        return;
    }

    for (int i = 0; i < games; i++) {
        matches[i] = match_game(sorted_games[i]);
    }
    for (int i = 0; i < menu->browser.entries; i++) {
        entry_t *entry = &menu->browser.list[i];
        // The library has the other games. Folders and files only show up once there is something to look for.
        bool skip = games > 0 && (browser_entry_is_game(entry) ? browser_entry_is_in_library(menu, entry) : !query[0]);
        matches[games + i] = skip ? NAME_NO_MATCH : name_match(entry->name, query);
    }
    for (name_match_t match = NAME_MATCH_START; match > NAME_NO_MATCH; match--) {
        for (int i = 0; i < candidates; i++) {
            if (matches[i] == match) {
                results[result_count++] = i < games ? sorted_games[i] : -1 - (i - games);
            }
        }
    }
    free(matches);
}

bool browser_search_is_active(void) {
    return search_active;
}

void browser_search_close(void) {
    search_active = false;
    free(results);
    results = NULL;
    result_count = 0;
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
    search_active = true;
    return_mode = opened_from;
    in_results = false;
    query[0] = '\0';
    key_row = 0;
    key_column = 0;
    find_results(menu);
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
        return true;
    }
    menu->browser.selected = -1 - results[selected];
    menu->browser.entry = &menu->browser.list[menu->browser.selected];
    browser_search_close();
    return false;
}

static bool process_results(menu_t *menu) {
    int steps = menu->actions.go_fast ? 10 : 1;
    if (menu->actions.enter) {
        return open_result(menu);
    }
    if (menu->actions.back || menu->actions.options || (menu->actions.go_up && selected == 0)) {
        in_results = false;
        sound_play_effect(menu->actions.back ? SFX_EXIT : SFX_CURSOR);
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
    if (menu->actions.enter) {
        if (length + 1 < sizeof(query)) {
            query[length] = keys[key_row][key_column];
            query[length + 1] = '\0';
            find_results(menu);
            sound_play_effect(SFX_ENTER);
        }
    } else if (menu->actions.back) {
        if (length > 0) {
            query[length - 1] = '\0';
            find_results(menu);
        } else {
            leave(menu);
        }
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.options || (menu->actions.go_down && key_row == KEY_ROWS - 1)) {
        if (result_count > 0) {
            in_results = true;
            sound_play_effect(SFX_CURSOR);
        }
    } else if (menu->actions.go_down || (menu->actions.go_up && key_row > 0)) {
        key_row += menu->actions.go_down ? 1 : -1;
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.go_left || menu->actions.go_right) {
        key_column = (key_column + (menu->actions.go_right ? 1 : KEY_COLUMNS - 1)) % KEY_COLUMNS;
        sound_play_effect(SFX_CURSOR);
    }
}

bool browser_search_process(menu_t *menu) {
    if (!search_active) {
        return false;
    }
    if (menu->actions.settings) {
        leave(menu);
        sound_play_effect(SFX_EXIT);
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
        return;
    }
    const library_game_t *game = library_index_get(results[index]);
    const char *path = library_index_text(game->path);
    char full_path[512];
    snprintf(full_path, sizeof(full_path), "%s%s", menu->storage_prefix, path);
    playtime_entry_t *playtime = playtime_get_if_cached(&menu->playtime, full_path);
    snprintf(row->text, sizeof(row->text), "%s", library_index_text(game->title));
    game_name_get_version(file_basename((char *)path), row->note, sizeof(row->note));
    ui_components_list_format_date(row->detail, sizeof(row->detail), playtime ? playtime->last_played : 0, menu->current_time);
}

static void draw_text(menu_font_style_t style, rdpq_align_t align, int y, const char *text) {
    canvas_text(&(rdpq_textparms_t) {
        .style_id = style, .width = TEXT_WIDTH, .height = 24, .align = align, .disable_aa_fix = true,
    }, TEXT_X, y, text, strlen(text));
}

static void draw_keyboard(void) {
    static int16_t columns[KEY_COLUMNS + 1];
    char text[KEY_ROWS * 2 * KEY_COLUMNS];
    int length = 0;
    for (int row = 0; row < KEY_ROWS; row++) {
        for (int i = 0; i < KEY_COLUMNS; i++) {
            columns[i] = (i + 1) * KEY_WIDTH;
            text[length++] = keys[row][i];
            text[length++] = i + 1 < KEY_COLUMNS ? '\t' : '\n';
        }
    }
    columns[KEY_COLUMNS - 1] = 0;

    bool has_bar = !in_results && look_has_selection();
    if (!in_results && !has_bar) {
        int x = KEYS_X + (key_column * KEY_WIDTH);
        int y = KEYS_Y + (key_row * KEY_HEIGHT);
        ui_components_box_draw(x - 14, y - 2, x + 23, y + KEY_HEIGHT - 2, ui_components_list_bar_color(true));
    }
    canvas_text(&(rdpq_textparms_t) {
        .style_id = in_results ? STL_GRAY : STL_DEFAULT, .height = DISPLAY_HEIGHT, .tabstops = columns,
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
    if (query[0]) {
        snprintf(text, sizeof(text), "%s_", query);
        draw_text(STL_YELLOW, ALIGN_LEFT, QUERY_Y, text);
    } else {
        draw_text(STL_GRAY, ALIGN_LEFT, QUERY_Y, searches_library(menu) ? "Search all games" : "Search this folder");
    }
    snprintf(text, sizeof(text), result_count == 0 ? "Nothing found" : query[0] ? "%d found" : "%d", result_count);
    draw_text(result_count > 0 ? STL_GRAY : STL_ORANGE, ALIGN_RIGHT, QUERY_Y, text);

    draw_keyboard();
    ui_components_box_draw(VISIBLE_AREA_X0, LINE_Y, VISIBLE_AREA_X1, LINE_Y + 2, ui_components_get_highlight_color());
    ui_components_list_draw(LINE_Y + 2, result_count, in_results ? selected : -1, get_row, menu);
}

void browser_search_draw_actions(void) {
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "%s",
        in_results ? "A: Open\nB: Keyboard" : query[0] ? "A: Type\nB: Delete" : "A: Type\nB: Close"
    );
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_RIGHT, VALIGN_TOP,
        "Start: Close\n%s",
        in_results ? "" : result_count > 0 ? "R: Games found" : ""
    );
}
