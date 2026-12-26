#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../bookkeeping.h"
#include "../browser_grid.h"
#include "../fonts.h"
#include "../game_name.h"
#include "../game_type.h"
#include "../favorites.h"
#include "../library_index.h"
#include "../list_view.h"
#include "../look.h"
#include "../playtime.h"
#include "../sound.h"
#include "../start_menu.h"
#include "../time_text.h"
#include "../ui_components/constants.h"
#include "utils/fs.h"
#include "views.h"

typedef enum {
    TAB_HISTORY,
    TAB_FAVORITES,
    TAB_PLAYTIME,
    TAB_COUNT
} tab_t;

typedef struct {
    int item;                       // In the history or the favorites
    playtime_entry_t *playtime;     // NULL if the game was never played
    const char *path;
    int game;                       // In the library, or -1
} game_t;

static tab_t tab = TAB_HISTORY;
static game_t *games = NULL;
static int game_count = 0;
static int selected = -1;
static struct {
    int position;
    char *path;
} last_selected[TAB_COUNT];

static bool open_selected = false;     // In the playtime list
static bool confirm_remove = false;


static bool resolve_playtime_entry_path(menu_t *menu, playtime_entry_t *entry) {
    if (!menu || !entry) {
        return false;
    }

    char resolved_path[512];
    if (resolve_existing_rom_path(menu->storage_prefix, entry->path, resolved_path, sizeof(resolved_path))) {
        if (!entry->path || strcmp(entry->path, resolved_path) != 0) {
            playtime_set_path(entry, resolved_path);
            menu->playtime.dirty = true;
        }
        return true;
    }
    if (entry->game_id[0] == '\0') {
        return false;
    }

    ui_components_messagebox_show("Looking for the game on the SD card...");
    if (!rom_info_resolve_stable_id_path(menu->storage_prefix, entry->game_id, entry->path, resolved_path, sizeof(resolved_path))) {
        return false;
    }

    menu->playtime.dirty = true;
    return playtime_set_path(entry, resolved_path);
}

static bookkeeping_item_t *get_items(menu_t *menu) {
    return tab == TAB_FAVORITES ? menu->bookkeeping.favorite_items : menu->bookkeeping.history_items;
}

static int compare_playtime(const void *a, const void *b) {
    const playtime_entry_t *lhs = ((const game_t *)a)->playtime;
    const playtime_entry_t *rhs = ((const game_t *)b)->playtime;

    if (lhs->total_seconds < rhs->total_seconds) return 1;
    if (lhs->total_seconds > rhs->total_seconds) return -1;
    if (lhs->last_played < rhs->last_played) return 1;
    if (lhs->last_played > rhs->last_played) return -1;
    return 0;
}

static void add_game(int item, playtime_entry_t *playtime, const char *path) {
    games[game_count++] = (game_t) {
        .item = item,
        .playtime = playtime,
        .path = path,
        .game = library_index_find(path, 0),
    };
}

static void free_games(void) {
    browser_grid_refresh();
    free(games);
    games = NULL;
    game_count = 0;
}

static void load_games(menu_t *menu) {
    free_games();
    int capacity = tab == TAB_PLAYTIME ? (int)menu->playtime.count : tab == TAB_FAVORITES ? FAVORITES_COUNT : HISTORY_COUNT;
    games = malloc((capacity + 1) * sizeof(*games));
    if (!games) {
        return;
    }

    if (tab == TAB_PLAYTIME) {
        for (int i = 0; i < capacity; i++) {
            playtime_entry_t *entry = &menu->playtime.entries[i];
            if (entry->total_seconds > 0 && entry->path) {
                add_game(-1, entry, entry->path);
            }
        }
        qsort(games, game_count, sizeof(*games), compare_playtime);
        return;
    }

    bookkeeping_item_t *items = get_items(menu);
    for (int i = 0; i < capacity; i++) {
        if (items[i].bookkeeping_type != BOOKKEEPING_TYPE_EMPTY && path_has_value(items[i].primary_path)) {
            const char *path = path_get(items[i].primary_path);
            add_game(i, playtime_get_if_cached(&menu->playtime, path), path);
        }
    }
}

/** Stay on the same game, also when it is in another place now. Without it, stay in the same place. */
static void restore_selection(void) {
    selected = last_selected[tab].position;
    for (int i = 0; i < game_count && last_selected[tab].path; i++) {
        if (strcmp(games[i].path, last_selected[tab].path) == 0) {
            selected = i;
            break;
        }
    }
    if (selected >= game_count) {
        selected = game_count - 1;
    }
}

static void save_selection(void) {
    free(last_selected[tab].path);
    last_selected[tab].path = selected >= 0 ? strdup(games[selected].path) : NULL;
    last_selected[tab].position = selected >= 0 ? selected : 0;
}

void view_history_select(const char *path) {
    for (int i = 0; i < TAB_COUNT; i++) {
        free(last_selected[i].path);
        last_selected[i].path = strdup(path);
    }
}

static void open_emulated_game(menu_t *menu, const char *path) {
    path_free(menu->load.emulated_path);
    menu->load.emulated_path = path_create(path);
    menu->load.back_mode = menu->mode;
    menu->next_mode = MENU_MODE_LOAD_EMULATOR;
    sound_play_effect(SFX_ENTER);
}

/** Finding a game that moved can take seconds, so this comes after drawing. */
static void open_playtime_entry(menu_t *menu) {
    playtime_entry_t *entry = games[selected].playtime;
    if (game_type_is_disk(entry->path)) {
        path_free(menu->load.disk_path);
        menu->load.disk_path = path_create(entry->path);
        menu->load.back_mode = MENU_MODE_PLAYTIME;
        menu->next_mode = MENU_MODE_LOAD_DISK;
        sound_play_effect(SFX_ENTER);
    } else if (game_type_is_emulated(entry->path)) {
        open_emulated_game(menu, entry->path);
    } else if (resolve_playtime_entry_path(menu, entry) && entry->path) {
        if (menu->load.rom_path) {
            path_free(menu->load.rom_path);
        }
        menu->load.rom_path = path_create(entry->path);
        menu->load.load_history_id = -1;
        menu->load.load_favorite_id = -1;
        menu->load.back_mode = MENU_MODE_PLAYTIME;
        menu->next_mode = MENU_MODE_LOAD_ROM;
        sound_play_effect(SFX_ENTER);
    } else {
        menu_show_error(menu, ERROR_TEXT_GAME_MISSING);
    }
    games[selected].path = entry->path;
}

static void open_item(menu_t *menu) {
    int item = games[selected].item;
    if (get_items(menu)[item].bookkeeping_type == BOOKKEEPING_TYPE_EMULATED) {
        open_emulated_game(menu, games[selected].path);
        return;
    }
    menu->load.load_favorite_id = tab == TAB_FAVORITES ? item : -1;
    menu->load.load_history_id = tab == TAB_HISTORY ? item : -1;
    menu->load.back_mode = menu->mode;
    menu->next_mode = get_items(menu)[item].bookkeeping_type == BOOKKEEPING_TYPE_DISK ? MENU_MODE_LOAD_DISK : MENU_MODE_LOAD_ROM;
    sound_play_effect(SFX_ENTER);
}

static void remove_favorite(menu_t *menu) {
    bookkeeping_favorite_remove(&menu->bookkeeping, games[selected].item);
    load_games(menu);
    if (selected >= game_count) {
        selected = game_count - 1;
    }
}

static bool get_grid_game(void *arg, int index, char *path, size_t size) {
    snprintf(path, size, "%s", games[index].path);
    return true;
}

static void get_row(void *arg, int index, list_row_t *row);

static browser_grid_list_t get_grid(menu_t *menu) {
    return (browser_grid_list_t) {
        .id = games, .count = game_count, .selected = selected,
        .get_row = get_row, .get_game = get_grid_game, .arg = menu,
    };
}

static void process(menu_t *menu) {
    static const menu_mode_t left[TAB_COUNT] = { MENU_MODE_BROWSER, MENU_MODE_HISTORY, MENU_MODE_FAVORITE };
    static const menu_mode_t right[TAB_COUNT] = { MENU_MODE_FAVORITE, MENU_MODE_PLAYTIME, MENU_MODE_DISCOVER };

    if (start_menu_process(menu)) {
        return;
    }

    if (confirm_remove) {
        if (menu->actions.enter || menu->actions.back) {
            confirm_remove = false;
            sound_play_effect(menu->actions.enter ? SFX_ENTER : SFX_EXIT);
        }
        if (menu->actions.enter) {
            remove_favorite(menu);
        }
        return;
    }

    bool is_grid = list_view_is_grid(menu);
    bool changes_tab = !is_grid || menu->actions.go_fast;

    if (is_grid && browser_grid_move(menu, &selected, game_count)) {
        return;
    } else if (!is_grid && (menu->actions.go_down || menu->actions.go_up)) {
        int steps = menu->actions.go_fast ? 10 : 1;
        int target = menu->actions.go_down ? selected + steps : selected - steps;
        if (target >= game_count) {
            target = game_count - 1;
        }
        if (target < 0) {
            target = game_count > 0 ? 0 : -1;
        }
        if (target != selected) {
            selected = target;
            sound_play_effect(SFX_CURSOR);
        }
    } else if (menu->actions.enter && selected >= 0) {
        if (tab == TAB_PLAYTIME) {
            open_selected = true;
        } else {
            open_item(menu);
        }
    } else if (menu->actions.back) {
        menu->next_mode = MENU_MODE_BROWSER;
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.go_left && changes_tab) {
        menu->next_mode = left[tab];
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.go_right && changes_tab) {
        menu->next_mode = right[tab];
        if (menu->next_mode == MENU_MODE_DISCOVER && library_index_count() == 0 && !library_index_is_loading()) {
            menu->next_mode = MENU_MODE_BROWSER;
        }
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.settings) {
        start_menu_open(menu, game_count > 0);
    } else if (menu->actions.look && game_count > 0) {
        list_view_toggle(menu);
        sound_play_effect(SFX_SETTING);
    } else if (tab == TAB_FAVORITES && menu->actions.options && selected >= 0) {
        confirm_remove = true;
        sound_play_effect(SFX_SETTING);
    } else if (menu->actions.options && selected >= 0) {
        favorites_toggle(menu, games[selected].path);
    }
}

static void get_title(const game_t *game, char *out, size_t size) {
    if (game->game >= 0) {
        snprintf(out, size, "%s", library_index_text(library_index_get(game->game)->title));
    } else {
        game_name_from_file(file_basename((char *)game->path), out, size);
    }
}

static void get_row(void *arg, int index, list_row_t *row) {
    menu_t *menu = arg;
    const game_t *game = &games[index];
    get_title(game, row->text, sizeof(row->text));
    row->game = game->game;
    game_name_get_version(file_basename((char *)game->path), row->note, sizeof(row->note));
    library_index_tell_apart(game->game, false, row->note, sizeof(row->note));
    if (tab == TAB_PLAYTIME) {
        time_text_duration(game->playtime->total_seconds, row->detail, sizeof(row->detail));
        row->detail_style = STL_DEFAULT;
        row->bar = (float)game->playtime->total_seconds / (float)games[0].playtime->total_seconds;
    } else if (game->playtime) {
        time_text_days_ago(game->playtime->last_played, menu->current_time, row->detail, sizeof(row->detail));
    }
}

static void draw(menu_t *menu, surface_t *display) {
    static const char *empty[TAB_COUNT] = {
        "Games you start appear here.",
        "No favorites yet.\n\nPress R on a game in any list to add it.",
        "Games you have played appear here, the most played first.",
    };

    canvas_begin(display);
    bool is_grid = game_count > 0 && list_view_is_grid(menu);
    if (game_count > 0 && !is_grid) {
        look_begin_screen(LOOK_LIST);
    }
    ui_components_background_draw();
    ui_components_tabs_common_draw(1 + tab);
    ui_components_layout_draw_tabbed();

    if (game_count == 0) {
        ui_components_main_text_draw(STL_GRAY, ALIGN_CENTER, VALIGN_CENTER, "%s", empty[tab]);
    }
    if (is_grid) {
        browser_grid_list_t grid = get_grid(menu);
        browser_grid_draw(&grid);
    } else {
        ui_components_list_draw(0, game_count, selected, get_row, menu);
    }

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "%sC◀ ▶: Tabs\n"
        "B: Back",
        selected >= 0 ? "A: Open | " : ""
    );
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_RIGHT, VALIGN_TOP,
        "Start: Search, settings\n%s%s",
        selected < 0 ? "" : list_view_hint(menu),
        selected < 0 ? "" : tab == TAB_FAVORITES ? "R: Remove"
            : favorites_has(menu, games[selected].path) ? "R: Unfavorite" : "R: Favorite"
    );
    ui_components_actions_bar_clock_draw(menu->current_time);
    start_menu_draw();

    if (confirm_remove) {
        char title[GAME_NAME_LENGTH];
        get_title(&games[selected], title, sizeof(title));
        ui_components_messagebox_draw("Remove %s from the favorites?\n\nA: Remove   B: Cancel", title);
    }

    canvas_show();
}

static void init(menu_t *menu, tab_t new_tab) {
    tab = new_tab;
    confirm_remove = false;
    open_selected = false;
    load_games(menu);
    restore_selection();
}

static void show(menu_t *menu, surface_t *display) {
    int last = selected;
    process(menu);
    bool is_grid = game_count > 0 && list_view_is_grid(menu);
    browser_grid_list_t grid = get_grid(menu);
    bool grid_busy = is_grid && browser_grid_prepare(menu, &grid, selected != last);
    draw(menu, display);
    if (open_selected) {
        open_selected = false;
        open_playtime_entry(menu);
    }

    bool is_rom = selected >= 0 && !game_type_is_disk(games[selected].path) && !game_type_is_emulated(games[selected].path);
    view_load_rom_prepare_selected(menu, is_rom && !grid_busy ? games[selected].path : NULL);

    if (menu->next_mode != menu->mode) {
        if (is_grid) {
            if (menu->next_mode == MENU_MODE_LOAD_ROM) {
                browser_grid_leave_to_game(&grid);
            }
            browser_grid_leave(&grid);
        }
        save_selection();
        free_games();
    }
}

void view_favorite_init(menu_t *menu) {
    init(menu, TAB_FAVORITES);
}

void view_favorite_display(menu_t *menu, surface_t *display) {
    show(menu, display);
}

void view_history_init(menu_t *menu) {
    init(menu, TAB_HISTORY);
}

void view_history_display(menu_t *menu, surface_t *display) {
    show(menu, display);
}

void view_playtime_init(menu_t *menu) {
    init(menu, TAB_PLAYTIME);
}

void view_playtime_display(menu_t *menu, surface_t *display) {
    show(menu, display);
    if (menu->next_mode != MENU_MODE_PLAYTIME) {
        playtime_save_if_dirty(&menu->playtime);
    }
}
