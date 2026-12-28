/**
 * @file discover.c
 * @brief The Discover tab, and "More like this" of a game: rows of covers to pick a game from
 * @ingroup view
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "../browser_grid.h"
#include "../cover_pack.h"
#include "../discover_shelves.h"
#include "../favorites.h"
#include "../fonts.h"
#include "../library_check.h"
#include "../library_index.h"
#include "../look.h"
#include "../menu.h"
#include "../remote.h"
#include "../sound.h"
#include "../start_menu.h"
#include "../time_text.h"
#include "../ui_components/constants.h"
#include "utils/fs.h"
#include "utils/memory.h"
#include "utils/random_seed.h"
#include "utils/date_text.h"
#include "views.h"

#define ROWS_MAX        (5)
#define ROWS_VISIBLE    (2)
#define COLUMNS         (4)
#define TILE_GAP        (4)
#define TILE_X          (VISIBLE_AREA_X0 + BORDER_THICKNESS + 2)
#define TEXT_HEIGHT     (19)
#define ROW_Y           (VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS + 2)
#define ROW_HEIGHT      (TEXT_HEIGHT + COVER_PACK_HEIGHT + 9)
#define INFO_Y          (LAYOUT_ACTIONS_SEPARATOR_Y - 3 - (3 * TEXT_HEIGHT))
#define INFO_WIDTH      ((COLUMNS * (COVER_PACK_WIDTH + TILE_GAP)) - TILE_GAP)

#define COVER_SLOTS     (20)    // The visible ones, the next row, and the next covers in this row
#define COVER_SLOTS_4MB (ROWS_VISIBLE * COLUMNS)
#define COVER_BYTES     (COVER_PACK_WIDTH * COVER_PACK_HEIGHT * 2 + 1024)
#define OTHER_BYTES     (160 * 1024)    // What the rest of the menu needs
#define OTHER_BYTES_4MB (48 * 1024)
#define LISTS_OTHER_BYTES (64 * 1024)   // For the names and pictures on the shelves
#define IMAGE_RETRY_MS  (3000)
#define PAGES_MAX       (8)

typedef enum {
    ROW_CONTINUE,
    ROW_TONIGHT,
    ROW_NOT_PLAYED,
    ROW_MONTH,
    ROW_FORGOTTEN,
    ROW_SIMILAR,
    ROW_DEVELOPER,
} row_kind_t;

typedef struct {
    row_kind_t kind;
    int selected;
    shelf_t shelf;
} row_t;

typedef struct {
    row_t rows[ROWS_MAX];
    int count;
    int selected;
    int game;               // For "More like this"
    path_t *game_path;      // The game this page is about, and where B on its page goes
    menu_mode_t back_mode;
} page_t;

typedef struct {
    int game;               // -1 if the slot is free
    surface_t *cover;       // From the cover pack. Without one, `boxart` finds the image.
    component_boxart_t *boxart;
    bool try_again;         // The pack could not be read
    bool try_image_again;   // The card could not be read
    uint32_t last_used;
} slot_t;

static page_t pages[PAGES_MAX];     // The first one is the tab, the others are "More like this"
static int current_page = 0;
static played_list_t *played = NULL;
static int library_revision = 0;    // Of `played`
static int shuffled_count = 0;      // Games in the library when the random rows were filled
static int tonight_players = 1;
static bool players_changed = false;
static int missing_count = 0;       // When the rows were filled
static int month_day = -1;          // The day that the row of the month is for

static slot_t slots[COVER_SLOTS];
static uint32_t frame = 0;
static bool load_failed = false;     // In this frame, so a cover on the screen may still come


static path_t *get_path (menu_t *menu, int game) {
    path_t *path = path_init(menu->storage_prefix, "/");
    path_push(path, library_index_text(library_index_get(game)->path));
    return path;
}

static row_t *selected_row (void) {
    page_t *page = &pages[current_page];
    return page->count > 0 ? &page->rows[page->selected] : NULL;
}

static int selected_game (void) {
    const row_t *row = selected_row();
    return row && row->shelf.count > 0 ? row->shelf.games[row->selected] : -1;
}

static bool is_empty (const page_t *page) {
    for (int i = 0; i < page->count; i++) {
        if (page->rows[i].shelf.count > 0) {
            return false;
        }
    }
    return true;
}

/** Add a row, or fill it again. The selected game stays selected. An empty row is left out, except for tonight, which can change. */
static void set_row (page_t *page, row_kind_t kind, shelf_t shelf) {
    int position = 0;
    while (position < page->count && page->rows[position].kind < kind) {
        position++;
    }
    bool exists = position < page->count && page->rows[position].kind == kind;
    bool wanted = shelf.count > 0 || kind == ROW_TONIGHT;
    row_t *row = &page->rows[position];
    if (!exists && wanted) {
        memmove(row + 1, row, (page->count - position) * sizeof(*row));
        *row = (row_t) { .kind = kind };
        page->count++;
        page->selected += position <= page->selected && page->count > 1;
    } else if (exists && !wanted) {
        page->count--;
        memmove(row, row + 1, (page->count - position) * sizeof(*row));
        page->selected -= position < page->selected;
    }
    if (wanted) {
        for (int i = 0; row->shelf.count > 0 && i < shelf.count; i++) {
            if (shelf.games[i] == row->shelf.games[row->selected]) {
                row->selected = i;
                break;
            }
        }
        row->shelf = shelf;
        if (row->selected >= shelf.count) {
            row->selected = shelf.count > 0 ? shelf.count - 1 : 0;
        }
    }
    if (page->selected >= page->count) {
        page->selected = page->count > 0 ? page->count - 1 : 0;
    }
}

static const shelf_t *home_shelf (row_kind_t kind) {
    for (int i = 0; i < pages[0].count; i++) {
        if (pages[0].rows[i].kind == kind) {
            return &pages[0].rows[i].shelf;
        }
    }
    return NULL;
}

static shelf_t get_random_shelf (menu_t *menu, row_kind_t kind) {
    const shelf_t *recent = home_shelf(ROW_CONTINUE), *tonight = home_shelf(ROW_TONIGHT), *not_played = home_shelf(ROW_NOT_PLAYED);
    const shelf_t *month = home_shelf(ROW_MONTH);
    uint32_t seed = random_seed();
    switch (kind) {
        case ROW_TONIGHT: return discover_tonight(tonight_players, seed, (const shelf_t *[]) { recent, not_played, month }, 3);
        case ROW_NOT_PLAYED: return discover_not_played(played, seed, (const shelf_t *[]) { tonight, month }, 2);
        default: return discover_month(menu->current_time, (const shelf_t *[]) { recent, tonight, not_played, home_shelf(ROW_FORGOTTEN) }, 4);
    }
}

/** Choose other games for one of the random rows. */
static void shuffle_row (menu_t *menu, row_kind_t kind) {
    set_row(&pages[0], kind, get_random_shelf(menu, kind));
}

static int count_controllers (void) {
    int count = 0;
    JOYPAD_PORT_FOREACH (port) {
        joypad_style_t style = joypad_get_style(port);
        count += style == JOYPAD_STYLE_N64 || style == JOYPAD_STYLE_GCN;
    }
    return count > 0 ? count : 1;
}

static void set_players (menu_t *menu, int players) {
    if (players != tonight_players) {
        tonight_players = players;
        if (pages[0].count > 0) {
            shuffle_row(menu, ROW_TONIGHT);
        }
    }
}

static void build_home (menu_t *menu) {
    page_t *page = &pages[0];
    // The rows of a new list start with the first few games that were found.
    bool was_empty = is_empty(page);
    bool first_time = was_empty || library_index_count() > 2 * shuffled_count;
    shelf_t recent = discover_continue(played);
    set_row(page, ROW_CONTINUE, recent);
    set_row(page, ROW_FORGOTTEN, discover_forgotten(played, menu->current_time, &recent));
    if (first_time) {
        shuffled_count = library_index_count();
        shuffle_row(menu, ROW_TONIGHT);
        shuffle_row(menu, ROW_NOT_PLAYED);
    } else if (!home_shelf(ROW_NOT_PLAYED)) {
        shuffle_row(menu, ROW_NOT_PLAYED);
    }
    // The clock can be set, or the menu left on overnight.
    struct tm *today = localtime(&menu->current_time);
    int day = today ? (today->tm_year * 366) + today->tm_yday : -1;
    if (first_time || day != month_day || !home_shelf(ROW_MONTH)) {
        month_day = day;
        shuffle_row(menu, ROW_MONTH);
    }
    if (was_empty) {
        page->selected = 0;
    }
}

static void build_similar (page_t *page) {
    shelf_t similar = discover_similar(page->game);
    set_row(page, ROW_SIMILAR, similar);
    set_row(page, ROW_DEVELOPER, discover_same_developer(page->game, &similar));
}

/** Only when the tab opens. Until then a game that is gone stays, so that A never opens another one. */
static void replace_missing_games (menu_t *menu) {
    if (missing_count == library_check_missing_count()) {
        return;
    }
    missing_count = library_check_missing_count();
    for (row_kind_t kind = ROW_TONIGHT; kind <= ROW_MONTH; kind++) {
        const shelf_t *shelf = home_shelf(kind);
        if (shelf) {
            shelf_t others = get_random_shelf(menu, kind);
            shelf_t replaced = *shelf;
            if (discover_replace_missing(&replaced, &others)) {
                set_row(&pages[0], kind, replaced);
            }
        }
    }
}

/** Longer rows where there is room, or all rows if there was no game yet. What is on the screen stays. */
static void add_new_games (menu_t *menu) {
    if (library_revision == library_index_get_revision()) {
        return;
    }
    played_list_t *with_new = discover_get_played(&menu->playtime, &menu->bookkeeping);
    if (!with_new) {
        return;     // Without memory it stays as it is
    }
    free(played);
    played = with_new;
    library_revision = library_index_get_revision();
    if (current_page > 0) {
        return;
    }
    if (is_empty(&pages[0])) {
        build_home(menu);
        return;
    }
    for (row_kind_t kind = ROW_TONIGHT; kind <= ROW_MONTH; kind++) {
        const shelf_t *shelf = home_shelf(kind);
        int max = kind == ROW_TONIGHT ? TONIGHT_GAMES : SHELF_GAMES_MAX;
        // A new row below the others moves nothing while the first one is selected.
        bool can_add = pages[0].selected == 0 && kind > pages[0].rows[pages[0].count - 1].kind;
        if (shelf ? shelf->count < max : can_add) {
            shelf_t longer = shelf ? *shelf : (shelf_t) { 0 };
            shelf_t others = get_random_shelf(menu, kind);
            discover_add_games(&longer, &others, max);
            set_row(&pages[0], kind, longer);
        }
    }
}

static int find_game (menu_t *menu) {
    return library_index_find(path_get(menu->load.rom_path), menu->load.rom_info.check_code);
}

bool discover_has_similar (menu_t *menu) {
    int game = find_game(menu);
    if (game < 0) {
        return false;
    }
    shelf_t similar = discover_similar(game);
    return similar.count > 0 || discover_same_developer(game, &similar).count > 0;
}

void discover_open_similar (menu_t *menu, void *arg) {
    (void)arg;
    int game = find_game(menu);
    if (game < 0) {
        return;
    }
    if (current_page == PAGES_MAX - 1) {
        path_free(pages[1].game_path);
        memmove(&pages[1], &pages[2], (PAGES_MAX - 2) * sizeof(pages[0]));
        current_page--;
    }
    current_page++;
    pages[current_page] = (page_t) {
        .game = game,
        .game_path = path_clone(menu->load.rom_path),
        .back_mode = menu->load.back_mode,
    };
    menu->next_mode = MENU_MODE_SIMILAR;
}

static void slot_free (slot_t *slot) {
    browser_grid_cover_free(slot->cover);
    if (slot->boxart) {
        ui_components_boxart_free(slot->boxart);
    }
    *slot = (slot_t) { .game = -1 };
}

static slot_t *find_slot (int game) {
    for (int i = 0; i < COVER_SLOTS; i++) {
        if (slots[i].game == game) {
            slots[i].last_used = frame;
            return &slots[i];
        }
    }
    return NULL;
}

void view_discover_free_covers (void) {
    for (int i = 0; i < COVER_SLOTS; i++) {
        slot_free(&slots[i]);
    }
}

/** Free something that is not on the screen. Its memory can be used in the next frame. Returns false if nothing is left. */
static bool make_room (void) {
    slot_t *oldest = NULL;
    for (int i = 0; i < COVER_SLOTS; i++) {
        if (slots[i].game >= 0 && slots[i].last_used != frame && (!oldest || slots[i].last_used < oldest->last_used)) {
            oldest = &slots[i];
        }
    }
    if (oldest) {
        slot_free(oldest);
        return true;
    }
    if (ui_components_boxart_forget_oldest()) {
        return true;
    }
    // The page of the selected game, which isn't open
    view_load_rom_free_prepared();
    return false;
}

static uint32_t image_failed_at = 0;

static void find_loose_image (menu_t *menu, slot_t *slot, const library_game_t *info) {
    if (!slot->boxart && !info->is_disk) {
        slot->boxart = ui_components_boxart_init(menu->storage_prefix, info->check_code, info->game_code, NULL, IMAGE_BOXART_FRONT);
        slot->try_image_again = !slot->boxart && ui_components_boxart_try_later();
        image_failed_at = slot->try_image_again ? get_ticks_ms() : image_failed_at;
    }
}

static surface_t *load_from_pack (const library_game_t *info) {
    // Without an Expansion Pak two rows of covers only fit at half the size.
    const char *path = library_index_text(info->path);
    return is_memory_expanded() ? cover_pack_load(path) : cover_pack_load_small(path);
}

/** Returns false if it read a cover, or if it needs another frame. One per frame keeps the menu smooth on a slow card. */
static bool load_cover (menu_t *menu, int game, bool visible) {
    const library_game_t *info = library_index_get(game);
    slot_t *known = find_slot(game);
    if (known) {
        if (known->try_again) {
            known->cover = load_from_pack(info);
            known->try_again = !known->cover && !cover_pack_is_missing();
            if (known->cover || known->try_again) {
                return known->try_again;
            }
        } else if (!known->try_image_again || get_ticks_ms() - image_failed_at < IMAGE_RETRY_MS) {
            return true;
        }
        find_loose_image(menu, known, info);
        return false;
    }
    if (!memory_is_free(COVER_BYTES + (is_memory_expanded() ? OTHER_BYTES : OTHER_BYTES_4MB))) {
        if (!visible) {
            return true;
        }
        if (make_room()) {
            return false;
        }
    }
    slot_t *slot = &slots[0];
    int count = is_memory_expanded() ? COVER_SLOTS : COVER_SLOTS_4MB;
    for (int i = 1; i < count; i++) {
        if (slots[i].game < 0 || (slot->game >= 0 && slots[i].last_used < slot->last_used)) {
            slot = &slots[i];
        }
    }
    slot_free(slot);

    slot->game = game;
    slot->last_used = frame;
    slot->cover = load_from_pack(info);
    slot->try_again = !slot->cover && cover_pack_is_unreadable();
    if (!slot->cover && !cover_pack_is_missing() && !slot->try_again) {
        slot->game = -1;    // Try again
        load_failed = true;
#ifdef FEATURE_PERF_TRACE
        debugf("NO MEMORY for the cover of %s\n", library_index_text(info->path));
#endif
        return true;
    }
    remote_note("DISCOVER cover of %s\n", library_index_text(info->path));
    if (!slot->cover) {
        find_loose_image(menu, slot, info);
    }
    return false;
}

/** Load a page of covers of a row. Returns false if one was read. */
static bool load_covers (menu_t *menu, int row, int page_offset, bool visible) {
    const page_t *page = &pages[current_page];
    if (row >= page->count) {
        return true;
    }
    const row_t *r = &page->rows[row];
    int first = ((r->selected / COLUMNS) + page_offset) * COLUMNS;
    for (int i = first; i < first + COLUMNS && i < r->shelf.count; i++) {
        if (!load_cover(menu, r->shelf.games[i], visible)) {
            return false;
        }
    }
    return true;
}

static int first_visible_row (void) {
    const page_t *page = &pages[current_page];
    int last = page->count > ROWS_VISIBLE ? page->count - ROWS_VISIBLE : 0;
    return page->selected < last ? page->selected : last;
}

/** Returns true if all are there. */
static bool prepare_covers (menu_t *menu) {
    if (look_is_screen(LOOK_DISCOVER)) {
        return !look_covers_are_loading();      // A look has its own covers
    }
    int selected = pages[current_page].selected;
    int first = first_visible_row();
    load_failed = false;
    return load_covers(menu, selected, 0, true)
        && load_covers(menu, first, 0, true)
        && load_covers(menu, first + 1, 0, true)
        && (!is_memory_expanded() || (load_covers(menu, first + 2, 0, false) && load_covers(menu, selected, 1, false)))
        && !load_failed;
}

void discover_open_game (menu_t *menu, int game) {
    const library_game_t *info = library_index_get(game);
    path_t *path = get_path(menu, game);
    if (file_is_missing(path_get(path))) {
        library_check_set_missing(path_get(path));
        path_free(path);
        menu_show_error(menu, ERROR_TEXT_GAME_MISSING);
        return;
    }
    if (info->is_disk) {
        path_free(menu->load.disk_path);
        menu->load.disk_path = path;
        menu->next_mode = MENU_MODE_LOAD_DISK;
    } else {
        path_free(menu->load.rom_path);
        menu->load.rom_path = path;
        menu->next_mode = MENU_MODE_LOAD_ROM;
    }
    menu->load.load_history_id = -1;
    menu->load.load_favorite_id = -1;
    menu->load.back_mode = menu->mode;
    sound_play_effect(SFX_ENTER);
}

/** Return to the page of the game that "More like this" was opened from. */
static void close_similar (menu_t *menu) {
    page_t *page = &pages[current_page--];
    path_free(menu->load.rom_path);
    menu->load.rom_path = page->game_path;
    menu->load.load_history_id = -1;
    menu->load.load_favorite_id = -1;
    menu->load.back_mode = page->back_mode;
    page->game_path = NULL;
    menu->next_mode = MENU_MODE_LOAD_ROM;
}

static bool move_selection (menu_t *menu) {
    page_t *page = &pages[current_page];
    row_t *row = selected_row();
    int selected_before = page->selected;
    int column_before = row->selected;
    if (menu->actions.go_up || menu->actions.go_down) {
        page->selected += menu->actions.go_up ? -1 : 1;
        if (page->selected < 0 || page->selected >= page->count) {
            page->selected = selected_before;
            return false;
        }
        // Stay in the same column of the screen.
        row = selected_row();
        int column = ((row->selected / COLUMNS) * COLUMNS) + (column_before % COLUMNS);
        row->selected = column < row->shelf.count ? column : row->shelf.count > 0 ? row->shelf.count - 1 : 0;
        return true;
    }
    if (menu->actions.go_left && row->selected > 0) {
        row->selected--;
    } else if (menu->actions.go_right && row->selected < row->shelf.count - 1) {
        row->selected++;
    }
    return row->selected != column_before;
}

static bool process (menu_t *menu) {
    row_t *row = selected_row();
    bool home = current_page == 0;

    if (start_menu_process(menu)) {
        return false;
    }

    if (home && menu->actions.go_fast && (menu->actions.go_left || menu->actions.go_right)) {
        menu->next_mode = menu->actions.go_left ? MENU_MODE_PLAYTIME : MENU_MODE_BROWSER;
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        if (home) {
            menu->next_mode = MENU_MODE_BROWSER;
        } else {
            close_similar(menu);
        }
    } else if (home && menu->actions.settings) {
        start_menu_open(menu, false);
    } else if (!row) {
        return false;
    } else if (menu->actions.enter && selected_game() >= 0) {
        discover_open_game(menu, selected_game());
    } else if (row->kind == ROW_TONIGHT && menu->actions.options) {
        set_players(menu, (tonight_players % DISCOVER_PLAYERS_MAX) + 1);
        row->selected = 0;
        menu->settings.tonight_players = tonight_players;
        players_changed = true;
        sound_play_effect(SFX_SETTING);
    } else if (menu->actions.options && selected_game() >= 0) {
        path_t *path = get_path(menu, selected_game());
        favorites_toggle(menu, path_get(path));
        path_free(path);
    } else if ((row->kind == ROW_TONIGHT || row->kind == ROW_NOT_PLAYED) && menu->actions.lz_context) {
        shuffle_row(menu, row->kind);
        selected_row()->selected = 0;
        sound_play_effect(SFX_SETTING);
    } else if (move_selection(menu)) {
        sound_play_effect(SFX_CURSOR);
        return true;
    }
    return false;
}

static void draw_text (menu_font_style_t style, rdpq_align_t align, int y, int x, int width, const char *text) {
    canvas_line(style, align, x, y, width, text, NULL);
}

static void format_played (char *out, size_t size, const played_t *game, time_t now) {
    if (game->last_played == 0 && game->seconds == 0) {
        snprintf(out, size, "Not played yet");
        return;
    }
    char length[24], day[24];
    time_text_duration(game->seconds, length, sizeof(length));
    time_text_days_ago(game->last_played, now, day, sizeof(day));
    day[0] = tolower((unsigned char)day[0]);
    snprintf(out, size, "%s %s%s%s", game->seconds < DISCOVER_PLAYED_SECONDS ? "Tried for" : "Played", length, now > 0 && day[0] ? ", " : "", now > 0 ? day : "");
}

/** A line with a gray text at the right, and the space that is left for another one. */
static void draw_line (int y, menu_font_style_t style, const char *text, const char *right_text) {
    int width = INFO_WIDTH;
    if (right_text[0]) {
        draw_text(STL_GRAY, ALIGN_RIGHT, y, TILE_X, INFO_WIDTH, right_text);
        width -= fonts_get_width(right_text) + (2 * TILE_GAP);
    }
    draw_text(style, ALIGN_LEFT, y, TILE_X, width, text);
}

/** Three lines about the selected game. */
static void draw_info (menu_t *menu, int game) {
    const library_game_t *info = library_index_get(game);
    path_t *path = get_path(menu, game);
    char facts[48] = "";
    int length = favorites_has(menu, path_get(path)) ? snprintf(facts, sizeof(facts), "Favorite") : 0;
    path_free(path);
    if (info->players_max > 0) {
        length += snprintf(facts + length, sizeof(facts) - length, "%s", length ? ", " : "");
        length += info->players_max == 1 ? snprintf(facts + length, sizeof(facts) - length, "1 player")
            : snprintf(facts + length, sizeof(facts) - length, "%d-%d players", info->players_min, info->players_max);
    }
    if (info->year) {
        snprintf(facts + length, sizeof(facts) - length, "%s%d", length ? ", " : "", info->year);
    }
    char history[64];
    format_played(history, sizeof(history), discover_find_played(played, info->best), menu->current_time);

    const char *genres = library_index_text(info->genres);
    const char *developer = library_index_text(info->developer);
    char kind[128];
    snprintf(kind, sizeof(kind), "%s%s%s", genres, genres[0] && developer[0] ? " by " : "", developer);

    draw_line(INFO_Y, STL_DEFAULT, library_index_text(info->title), facts);
    draw_line(INFO_Y + TEXT_HEIGHT, STL_DEFAULT, library_index_text(info->hook), "");
    draw_line(INFO_Y + (2 * TEXT_HEIGHT), STL_GRAY, kind, history);
}

static void format_row_title (char *out, size_t size, const row_t *row) {
    switch (row->kind) {
        case ROW_CONTINUE: snprintf(out, size, "Continue playing"); break;
        case ROW_TONIGHT: snprintf(out, size, "Tonight, for %d %s", tonight_players, tonight_players == 1 ? "player" : "players"); break;
        case ROW_NOT_PLAYED: snprintf(out, size, "Not played yet"); break;
        case ROW_MONTH: {
            const library_facts_t *facts = library_index_get_facts(row->shelf.games[0]);
            struct tm month = { .tm_mon = facts && facts->month > 0 ? facts->month - 1 : 0, .tm_mday = 1 };
            date_text(out, size, "Came out in %B", &month);
            break;
        }
        case ROW_FORGOTTEN: snprintf(out, size, "Forgotten favorites"); break;
        case ROW_SIMILAR: snprintf(out, size, "More like this"); break;
        case ROW_DEVELOPER:
            snprintf(out, size, "More by %s", library_index_text(library_index_get(row->shelf.games[0])->developer));
            break;
    }
}

static void draw_row (const row_t *row, int y, bool is_selected) {
    char text[96];
    format_row_title(text, sizeof(text), row);
    draw_text(is_selected ? STL_DEFAULT : STL_GRAY, ALIGN_LEFT, y, TILE_X, INFO_WIDTH - 60, text);
    if (row->shelf.count > COLUMNS) {
        snprintf(text, sizeof(text), "%d/%d", row->selected + 1, row->shelf.count);
        draw_text(STL_GRAY, ALIGN_RIGHT, y, TILE_X + INFO_WIDTH - 55, 55, text);
    }

    int first = (row->selected / COLUMNS) * COLUMNS;
    for (int i = first; i < first + COLUMNS && i < row->shelf.count; i++) {
        const slot_t *slot = find_slot(row->shelf.games[i]);
        const char *title = library_index_text(library_index_get(row->shelf.games[i])->title);
        char *escaped = ui_components_text_escape(title);
        browser_grid_draw_tile(
            slot ? slot->cover : NULL, slot ? slot->boxart : NULL, escaped ? escaped : title,
            TILE_X + ((i - first) * (COVER_PACK_WIDTH + TILE_GAP)), y + TEXT_HEIGHT + 2,
            COVER_PACK_WIDTH, COVER_PACK_HEIGHT, is_selected && i == row->selected
        );
        free(escaped);
    }
}

static void draw_actions (void) {
    const row_t *row = selected_row();
    bool tonight = row && row->kind == ROW_TONIGHT;
    bool random = tonight || (row && row->kind == ROW_NOT_PLAYED);      // Only on the tab
    ui_components_actions_bar_text_draw(
        STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP,
        "%s%s\nB: Back%s",
        selected_game() >= 0 ? "A: Open" : "",
        current_page > 0 ? "" : selected_game() >= 0 ? " | C◀ ▶: Tabs" : "C◀ ▶: Tabs",
        tonight ? " | R: Players" : selected_game() >= 0 ? " | R: Favorite" : ""
    );
    ui_components_actions_bar_text_draw(
        STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP,
        "%s\n%s",
        current_page > 0 ? "" : "Start: Search, settings",
        random ? "L: Other games" : ""
    );
}

/** What to say when the selected row is empty. On the tab that is always the one for tonight, which leaves out the games of other rows. */
static void format_nothing (char *out, size_t size, const char **more) {
    *more = "";
    if (current_page > 0) {
        snprintf(out, size, "No games found");
    } else if (!discover_has_suggestion(0)) {
        snprintf(out, size, "No suggestions");
        *more = "Your games are all in Files.";
    } else {
        snprintf(out, size, "No %sgames for %d %s", discover_has_suggestion(tonight_players) ? "other " : "", tonight_players, tonight_players == 1 ? "player" : "players");
    }
}

/** In the shapes of the look. */
static void draw_look (menu_t *menu) {
    static look_shelf_t shelves[ROWS_VISIBLE];
    const page_t *page = &pages[current_page];
    int first = first_visible_row(), count = 0;
    for (; count < ROWS_VISIBLE && first + count < page->count; count++) {
        const row_t *row = &page->rows[first + count];
        look_shelf_t *shelf = &shelves[count];
        format_row_title(shelf->title, sizeof(shelf->title), row);
        shelf->games = row->shelf.games;
        shelf->count = row->shelf.count;
        shelf->selected = row->selected;
        shelf->nothing[0] = '\0';
        shelf->nothing_more = "";
        if (shelf->count == 0) {
            format_nothing(shelf->nothing, sizeof(shelf->nothing), &shelf->nothing_more);
        }
    }
    look_draw_shelves(shelves, count, first, page->selected);
}

static void draw (menu_t *menu, surface_t *display) {
    canvas_begin(display);
    if (pages[current_page].count > 0) {
        look_begin_screen(LOOK_DISCOVER);
    }
    ui_components_background_draw();
    if (current_page == 0) {
        ui_components_tabs_common_draw(4);
        ui_components_layout_draw_tabbed();
    } else {
        ui_components_layout_draw();
    }

    if (look_is_screen(LOOK_DISCOVER)) {
        draw_look(menu);
        draw_actions();
        ui_components_actions_bar_note_draw();
        start_menu_draw();
        canvas_show();
        return;
    }

    const page_t *page = &pages[current_page];
    int first = first_visible_row();
    for (int i = 0; i < ROWS_VISIBLE && first + i < page->count; i++) {
        draw_row(&page->rows[first + i], ROW_Y + (i * ROW_HEIGHT), first + i == page->selected);
    }
    if (first + ROWS_VISIBLE < page->count) {
        char title[96];
        format_row_title(title, sizeof(title), &page->rows[first + ROWS_VISIBLE]);
        draw_text(STL_GRAY, ALIGN_LEFT, ROW_Y + (ROWS_VISIBLE * ROW_HEIGHT), TILE_X, INFO_WIDTH, title);
    }
    if (selected_game() >= 0) {
        draw_info(menu, selected_game());
    } else {
        char nothing[32], text[80];
        const char *more;
        format_nothing(nothing, sizeof(nothing), &more);
        snprintf(text, sizeof(text), "%s%s%s", nothing, more[0] ? ". " : "", more);
        draw_text(STL_GRAY, ALIGN_LEFT, INFO_Y, TILE_X, INFO_WIDTH, text);
    }
    draw_actions();
    ui_components_actions_bar_clock_draw(menu->current_time);
    start_menu_draw();

    canvas_show();
}

/** Load the page of the selected game, so that it opens at once. */
static void prepare_page (menu_t *menu) {
    int game = selected_game();
    if (game < 0 || library_index_get(game)->is_disk) {
        view_load_rom_prepare_selected(menu, NULL, false);
        return;
    }
    path_t *path = get_path(menu, game);
    view_load_rom_prepare_selected(menu, path_get(path), false);
    path_free(path);
}

/** Room for the lists of open_page and of the shelves. What the other tabs keep comes back by itself. */
static void make_room_for_lists (void) {
    size_t bytes = library_index_count() * (sizeof(played->games[0]) + sizeof(uint8_t)) + LISTS_OTHER_BYTES;
    bool is_first = !look_has_made_room();
    while (!memory_is_free(bytes) && look_make_room());
    if (is_first) {
        look_made_room();
    }
}

static void open_page (menu_t *menu) {
    for (int i = 0; i < COVER_SLOTS; i++) {
        slots[i].game = -1;
    }
    cover_pack_open(menu->storage_prefix);
    free(played);
    played = NULL;
    if (library_index_count() == 0) {
        return;
    }
    make_room_for_lists();
    played = discover_get_played(&menu->playtime, &menu->bookkeeping);
    library_revision = library_index_get_revision();
    if (!played) {
        menu_show_error(menu, ERROR_TEXT_MEMORY);
    }
}

void view_discover_init (menu_t *menu) {
    for (; current_page > 0; current_page--) {
        path_free(pages[current_page].game_path);
        pages[current_page].game_path = NULL;
    }
    open_page(menu);
    if (played) {
        set_players(menu, menu->settings.tonight_players ? menu->settings.tonight_players : count_controllers());
        build_home(menu);
        replace_missing_games(menu);
    }
}

void view_similar_init (menu_t *menu) {
    open_page(menu);
    if (played) {
        build_similar(&pages[current_page]);
    }
}

bool view_discover_is_open (void) {
    return played != NULL;
}

/** The tab without a library, or while it can't be read. */
static void show_without_library (menu_t *menu, surface_t *display) {
    if (menu->actions.back) {
        menu->next_mode = MENU_MODE_BROWSER;
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.go_left || menu->actions.go_right) {
        menu->next_mode = menu->actions.go_left ? MENU_MODE_PLAYTIME : MENU_MODE_BROWSER;
        sound_play_effect(SFX_CURSOR);
    }
    char found[32];
    bool is_looking = library_check_get_progress(found, sizeof(found));
    canvas_begin(display);
    ui_components_background_draw();
    ui_components_tabs_common_draw(4);
    ui_components_layout_draw_tabbed();
    ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER, library_index_is_loading() ? "The SD card can't be read right now.\nTrying again..."
        : menu->safe_start ? SAFE_START_NO_LIST
        : is_looking ? "Discover suggests what to play next.\n\nLooking at your games..."
        : library_check_why_empty() ? (char *)library_check_why_empty()
        : "Discover suggests what to play next.\n\nThere are no games on this SD card yet.");
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "C◀ ▶: Tabs\nB: Back");
    ui_components_actions_bar_clock_draw(menu->current_time);
    canvas_show();

}

void view_discover_display (menu_t *menu, surface_t *display) {
    if (!played && library_index_count() == 0) {
        show_without_library(menu, display);
        return;
    }
    if (!played) {
        view_discover_init(menu);   // The first games were found
    }
    if (!played) {
        return;
    }
    bool moved = process(menu);
    int controllers = count_controllers();
    if (!menu->settings.tonight_players && controllers > tonight_players) {
        // Somebody joined.
        set_players(menu, controllers);
    }
    frame++;    // Before drawing, so that the covers on the screen count as the newest
    draw(menu, display);
    if (menu->next_mode != menu->mode) {
        view_load_rom_prepare_selected(menu, NULL, false);
    } else if (!moved && menu_frame_has_time()) {
        add_new_games(menu);
        if (prepare_covers(menu)) {
            prepare_page(menu);
        }
    }
}

void view_discover_deinit (menu_t *menu) {
    if (players_changed) {
        players_changed = false;
        settings_save_soon();
    }
    view_discover_free_covers();
    free(played);
    played = NULL;
}
