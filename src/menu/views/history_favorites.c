#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../actions.h"
#include "../bookkeeping.h"
#include "../browser_grid.h"
#include "../fonts.h"
#include "../game_check.h"
#include "../game_name.h"
#include "../game_type.h"
#include "../favorites.h"
#include "../library_index.h"
#include "../list_view.h"
#include "../look.h"
#include "../menu.h"
#include "../playtime.h"
#include "../sound.h"
#include "../start_menu.h"
#include "../time_text.h"
#include "../ui_clock.h"
#include "../ui_components/constants.h"
#include "utils/fs.h"
#include "views.h"

#define LOOK_UPS    (8)         // Games in a frame, before anyone scrolls to them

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
    int library;                    // Games in the library when it was looked up, plus 1
    int check;                      // For game_check_is_missing()
    bool is_known;                  // The last three, see look_up()
} game_t;

static tab_t tab = TAB_HISTORY;
static game_t *games = NULL;
static int game_count = 0;
static int known_count = 0;         // The first games that check_games() has looked up
static int selected = -1;
static struct {
    int position;
    char *path;
} last_selected[TAB_COUNT];

static bool open_selected = false;
static enum { ASK_NOTHING, ASK_REMOVE, ASK_MISSING } question = ASK_NOTHING;
static bool say_missing = false;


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
    };
}

/** Only when it is needed. For all games at once it takes longer than a frame. */
static const game_t *look_up(int index) {
    game_t *game = &games[index];
    if (!game->is_known) {
        game->check = game_check_add(game->path);
        game->game = -1;
        game->is_known = true;
    }
    // The library can get this game later.
    if (game->game < 0 && game->library != library_index_count() + 1) {
        game->game = library_index_find(game->path, 0);
        game->library = library_index_count() + 1;
    }
    return game;
}

static void free_games(void) {
    browser_grid_refresh();
    free(games);
    games = NULL;
    game_count = known_count = 0;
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

void view_history_say_missing(void) {
    say_missing = true;
}

static void open_emulated_game(menu_t *menu, const char *path) {
    path_free(menu->load.emulated_path);
    menu->load.emulated_path = path_create(path);
    menu->load.back_mode = menu->mode;
    menu->next_mode = MENU_MODE_LOAD_EMULATOR;
    sound_play_effect(SFX_ENTER);
}

/** After searching for it: the game is gone, or the card can't be read. */
static void ask_missing(menu_t *menu) {
    if (file_is_missing(games[selected].path)) {
        question = ASK_MISSING;
        sound_play_effect(SFX_ERROR);
    } else {
        menu_show_error(menu, ERROR_TEXT_CARD_READ);
    }
}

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
        ask_missing(menu);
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

/** Finding a game that moved can take seconds, so this comes after drawing. */
static void open_game(menu_t *menu) {
    const char *path = games[selected].path;
    bool is_emulated = game_type_is_emulated(path);
    if (!game_type_is_disk(path) && file_is_missing(path)) {
        // Of the others, only a disk has its own search.
        bool is_moved = false;
        if (!is_emulated && tab != TAB_PLAYTIME) {
            bookkeeping_item_t *item = &get_items(menu)[games[selected].item];
            is_moved = view_load_rom_find_moved(menu, item);
            games[selected].path = path_get(item->primary_path);
        }
        if (!is_moved && (tab != TAB_PLAYTIME || is_emulated)) {
            ask_missing(menu);
            return;
        }
    }
    if (tab == TAB_PLAYTIME) {
        open_playtime_entry(menu);
    } else {
        open_item(menu);
    }
}

static void remove_game(menu_t *menu) {
    if (tab == TAB_FAVORITES) {
        bookkeeping_favorite_remove(&menu->bookkeeping, games[selected].item);
    } else if (tab == TAB_HISTORY) {
        bookkeeping_history_remove(&menu->bookkeeping, games[selected].item);
    } else {
        playtime_remove(&menu->playtime, games[selected].playtime);
    }
    load_games(menu);
    if (selected >= game_count) {
        selected = game_count - 1;
    }
}

static grid_file_t get_grid_path(void *arg, int index, char *path, size_t size) {
    snprintf(path, size, "%s", games[index].path);
    return GRID_GAME;
}

static bool is_gone(void *arg, int index) {
    return game_check_is_missing(look_up(index)->check);
}

static void get_row(void *arg, int index, list_row_t *row);

static int get_grid_game(void *arg, int index) {
    return look_up(index)->game;
}

static browser_grid_list_t get_grid(menu_t *menu) {
    return (browser_grid_list_t) {
        .id = games, .count = game_count, .selected = selected,
        .get_row = get_row, .get_path = get_grid_path, .is_gone = is_gone, .get_game = get_grid_game, .arg = menu,
    };
}

static void process(menu_t *menu) {
    static const menu_mode_t left[TAB_COUNT] = { MENU_MODE_BROWSER, MENU_MODE_HISTORY, MENU_MODE_FAVORITE };
    static const menu_mode_t right[TAB_COUNT] = { MENU_MODE_FAVORITE, MENU_MODE_PLAYTIME, MENU_MODE_DISCOVER };

    if (start_menu_process(menu)) {
        return;
    }

    if (question != ASK_NOTHING) {
        // A is harmless when the question comes as a surprise.
        bool remove = question == ASK_REMOVE ? menu->actions.enter : menu->actions.options;
        if (remove || menu->actions.enter || menu->actions.back) {
            question = ASK_NOTHING;
            sound_play_effect(remove ? SFX_ENTER : SFX_EXIT);
        }
        if (remove) {
            remove_game(menu);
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
        open_selected = true;
    } else if (menu->actions.back) {
        menu->next_mode = MENU_MODE_BROWSER;
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.go_left && changes_tab) {
        menu->next_mode = left[tab];
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.go_right && changes_tab) {
        menu->next_mode = right[tab];
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.settings) {
        start_menu_open(menu, game_count > 0);
    } else if (menu->actions.look && game_count > 0) {
        list_view_toggle(menu);
        sound_play_effect(SFX_SETTING);
    } else if (tab == TAB_FAVORITES && menu->actions.options && selected >= 0) {
        question = ASK_REMOVE;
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
    const game_t *game = look_up(index);
    get_title(game, row->text, sizeof(row->text));
    row->game = game->game;
    game_name_get_version(file_basename((char *)game->path), row->note, sizeof(row->note));
    library_index_tell_apart(game->game, false, row->note, sizeof(row->note));
    game_type_add_system(game->path, row->note, sizeof(row->note));
    row->system = game_type_get_system(game->path);
    if (tab == TAB_PLAYTIME) {
        time_text_duration(game->playtime->total_seconds, row->detail, sizeof(row->detail));
        row->detail_style = STL_DEFAULT;
        row->bar = (float)game->playtime->total_seconds / (float)games[0].playtime->total_seconds;
    } else if (game->playtime) {
        time_text_days_ago(game->playtime->last_played, menu->current_time, row->detail, sizeof(row->detail));
    }
    if (game_check_is_missing(game->check)) {
        row->style = row->detail_style = STL_GRAY;
        if (tab == TAB_PLAYTIME) {
            strcpy(row->note, "Not found");
        } else {
            strcpy(row->detail, "Not found");
        }
    }
}

static void draw(menu_t *menu, surface_t *display) {
    static const char *empty[TAB_COUNT] = {
        "Games you start appear here.",
        "No favorites yet.\n\nPress R on a game to add it.",
        "Your most played games appear here.",
    };

    canvas_begin(display);
    bool is_grid = game_count > 0 && list_view_is_grid(menu);
    look_begin_screen(is_grid ? LOOK_GRID : LOOK_LIST);
    ui_components_background_draw();
    ui_components_tabs_common_draw(1 + tab);
    ui_components_layout_draw_tabbed();

    if (game_count == 0) {
        ui_components_list_draw_empty(empty[tab]);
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

    if (question != ASK_NOTHING) {
        char title[GAME_NAME_LENGTH];
        get_title(&games[selected], title, sizeof(title));
        if (question == ASK_REMOVE) {
            ui_components_messagebox_draw("Remove %s from the favorites?\n\nA: Remove   B: Cancel", title);
        } else if (tab == TAB_PLAYTIME) {
            char total[24];
            time_text_duration(games[selected].playtime->total_seconds, total, sizeof(total));
            ui_components_messagebox_draw("%s is no longer on the SD card.\n\nCopy it to the card to play it. "
                "Removing it here also deletes its playtime, %s.\n\nA: OK   R: Remove", title, total);
        } else {
            ui_components_messagebox_draw("%s is no longer on the SD card.\n\nCopy it to the card to play it.\n\nA: OK   R: Remove from this list", title);
        }
    }

    canvas_show();
}

static void init(menu_t *menu, tab_t new_tab) {
    tab = new_tab;
    open_selected = false;
    load_games(menu);
    restore_selection();
    question = say_missing && selected >= 0 ? ASK_MISSING : ASK_NOTHING;
    say_missing = false;
}

/** While the player does nothing. */
static void check_games(menu_t *menu) {
    static uint32_t busy_at = 0;
    if (actions_any(menu)) {
        busy_at = ui_clock_ticks();
    } else if (ui_clock_ticks() - busy_at >= PREPARE_PAGE_TICKS && !ui_components_background_is_busy() && menu_frame_has_time()) {
        if (known_count < game_count) {
            for (int i = 0; i < LOOK_UPS && known_count < game_count; i++) {
                look_up(known_count++);
            }
        } else {
            game_check_poll();
        }
    }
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
        open_game(menu);
    } else if (menu->next_mode == menu->mode) {
        check_games(menu);
    }

    bool is_rom = selected >= 0 && !game_check_is_missing(look_up(selected)->check) && !game_type_is_disk(games[selected].path) && !game_type_is_emulated(games[selected].path);
    view_load_rom_prepare_selected(menu, is_rom ? games[selected].path : NULL, grid_busy);

    if (menu->next_mode != menu->mode) {
        if (is_grid && menu->next_mode == MENU_MODE_LOAD_ROM) {
            browser_grid_leave_to_game(&grid);
        }
        // Another list can go on with the covers. Freeing them means waiting for the RDP.
        if (is_grid || !menu_is_tab(menu->next_mode) || !is_memory_expanded()) {
            browser_grid_leave(is_grid ? &grid : NULL, menu->next_mode == MENU_MODE_LOAD_ROM);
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
