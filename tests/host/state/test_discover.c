// What stays on the Discover tab while the list of games is still being made.
#include <ctype.h>
#include <stdarg.h>
#include <libdragon.h>
#include "host.h"
#include "menu/menu_state.h"
#include "menu/library_index.h"
#include "menu/library_check.h"
#include "menu/time_text.h"
#include "utils/date_text.h"

// Nothing is drawn here.
#define BROWSER_GRID_H__
#define COVER_PACK_H__
#define FAVORITES_H__
#define FONTS_H__
#define LOOK_H__
#define MENU_H__
#define REMOTE_H__
#define SOUND_H__
#define START_MENU_H__
#define COMPONENTS_CONSTANTS_H__
#define FILESYSTEM_H__
#define MEMORY_H__
#define RANDOM_SEED_H__
#define VIEWS_H__

#define COVER_PACK_WIDTH            (128)
#define COVER_PACK_HEIGHT           (90)
#define VISIBLE_AREA_X0             (32)
#define VISIBLE_AREA_Y0             (24)
#define TAB_HEIGHT                  (20)
#define BORDER_THICKNESS            (4)
#define LAYOUT_ACTIONS_SEPARATOR_Y  (400)
#define ERROR_TEXT_MEMORY           ""
#define ERROR_TEXT_GAME_MISSING     ""
#define SAFE_START_NO_LIST          ""
#define JOYPAD_PORT_FOREACH(port)   for (int port = 0; port < 4; port++)
#define JOYPAD_STYLE_N64            (1)
#define JOYPAD_STYLE_GCN            (2)
#define joypad_get_style(port)      ((port) == 0)
#define random_seed()               ((uint32_t)rand())
#define memory_is_free(bytes)       ((void)(bytes), true)
#define look_make_room()            (false)
#define look_has_made_room()        (false)
#define look_made_room()            ((void)0)
#define look_begin_screen(screen)   ((void)0)
#define look_is_screen(screen)      (true)
#define look_covers_are_loading()   (true)
#define look_draw_shelves(shelves, count, first, selected)  ((void)(shelves), (void)(first))
#define cover_pack_open(prefix)     ((void)0)
#define browser_grid_cover_free(cover)      ((void)0)
#define browser_grid_draw_tile(...)         ((void)0)
#define canvas_begin(display)       ((void)0)
#define canvas_show()               ((void)0)
#define canvas_line(...)            ((void)0)
#define fonts_get_width(text)       (0)
#define favorites_has(...)          (false)
#define favorites_toggle(...)       ((void)0)
#define remote_note(...)            ((void)0)
#define settings_save_soon()        ((void)0)
#define sound_play_effect(effect)   ((void)0)
#define start_menu_process(menu)    (false)
#define start_menu_open(...)        ((void)0)
#define start_menu_draw()           ((void)0)
#define ui_components_background_draw()     ((void)0)
#define ui_components_tabs_common_draw(tab) ((void)0)
#define ui_components_layout_draw_tabbed()  ((void)0)
#define ui_components_layout_draw()         ((void)0)
#define ui_components_main_text_draw(...)   ((void)0)
#define ui_components_actions_bar_text_draw(...)    ((void)0)
#define ui_components_actions_bar_note_draw()       ((void)0)
#define ui_components_actions_bar_clock_draw(time)  ((void)0)
#define menu_frame_has_time()       (true)
#define view_load_rom_prepare_selected(...) ((void)0)
#define view_load_rom_free_prepared()       ((void)0)

typedef int menu_font_style_t;
typedef int rdpq_align_t;
typedef int joypad_style_t;
typedef struct component_boxart component_boxart_t;
typedef struct { char title[96]; const uint16_t *games; int count, selected; char nothing[32]; const char *nothing_more; } look_shelf_t;
enum { STL_DEFAULT, STL_GRAY, ALIGN_LEFT, ALIGN_RIGHT, ALIGN_CENTER, VALIGN_TOP, VALIGN_CENTER, IMAGE_BOXART_FRONT };

static bool file_is_missing (const char *path) { return false; }
static void menu_show_error (menu_t *menu, const char *text) { CHECK(!"error"); }
static uint32_t get_ticks_ms (void) { return 0; }
static surface_t *cover_pack_load (const char *path) { return NULL; }
static surface_t *cover_pack_load_small (const char *path) { return NULL; }
static bool cover_pack_is_missing (void) { return true; }
static bool cover_pack_is_unreadable (void) { return false; }
static component_boxart_t *ui_components_boxart_init (const char *prefix, uint64_t check_code, const char *code, void *arg, int type) { return NULL; }
static bool ui_components_boxart_try_later (void) { return false; }
static bool ui_components_boxart_forget_oldest (void) { return false; }
static void ui_components_boxart_free (component_boxart_t *boxart) { }
static char *ui_components_text_escape (const char *text) { return NULL; }

#include "menu/discover_shelves.c"
#include "menu/views/discover.c"

#define GAMES   (60)
static library_game_t games[GAMES];
static library_facts_t facts[GAMES];
static bool missing[GAMES];
static int count = 0, missing_games = 0, revision = 0;

bool is_memory_expanded (void) { return true; }
int library_index_count (void) { return count; }
const library_game_t *library_index_get (int game) { return &games[game]; }
const library_facts_t *library_index_get_facts (int game) { return &facts[game]; }
int library_index_get_revision (void) { return revision; }
bool library_index_is_loading (void) { return false; }
bool library_check_is_missing (int game) { return missing[game]; }
int library_check_missing_count (void) { return missing_games; }
bool library_check_get_progress (char *out, size_t size) { return false; }
const char *library_check_why_empty (void) { return NULL; }
void library_check_set_missing (const char *path) { }

/** The path of a game is its number. */
const char *library_index_text (uint32_t offset) {
    static char text[16];
    snprintf(text, sizeof(text), "%d", (int)offset);
    return offset ? text : "";
}

int library_index_find (const char *path, uint64_t check_code) {
    int game = atoi(strrchr(path, '/') + 1) - 1;
    return game >= 0 && game < count ? game : -1;
}

static menu_t menu;

static void publish (int new_count) {
    count = new_count;
    revision++;
}

static void set_gone (int game) {
    missing[game] = true;
    missing_games++;
}

static void show_frames (int frames) {
    for (int i = 0; i < frames; i++) {
        view_discover_display(&menu, NULL);
        memset(&menu.actions, 0, sizeof(menu.actions));
    }
}

static void open_tab (void) {
    view_discover_deinit(&menu);
    menu.mode = menu.next_mode = MENU_MODE_DISCOVER;
    view_discover_init(&menu);
    show_frames(3);
}

/** All games are new, and nothing was shown yet. */
static void start (int new_count) {
    view_discover_deinit(&menu);
    memset(pages, 0, sizeof(pages));
    memset(missing, 0, sizeof(missing));
    current_page = missing_count = missing_games = shuffled_count = 0;
    for (int i = 0; i < GAMES; i++) {
        games[i] = (library_game_t) { .path = i + 1, .title = i + 1, .genres = i + 1, .best = i, .players_min = 1, .players_max = 1, .suggest = 10 };
        memset(games[i].similar, 0xFF, sizeof(games[i].similar));
        facts[i] = (library_facts_t) { 0 };
    }
    publish(new_count);
}

/** The list is finished: many new games, other versions, and what is gone. */
static void finish_list (void) {
    for (int i = 0; i < GAMES; i++) {
        games[i].similar[0] = (i + 7) % GAMES;
        facts[i].month = 12;
    }
    publish(GAMES);
}

static bool starts_with (const shelf_t *shelf, const shelf_t *before) {
    return shelf && shelf->count >= before->count && memcmp(shelf->games, before->games, before->count * sizeof(before->games[0])) == 0;
}

int main (void) {
    static playtime_entry_t entries[2] = {
        { .path = "sd:/3", .game_id = "", .total_seconds = 7200, .last_played = 1000 },
        { .path = "sd:/5", .game_id = "", .total_seconds = 7200, .last_played = 900 },
    };
    menu.storage_prefix = "sd:/";
    menu.settings.tonight_players = 1;
    menu.current_time = 1797000000;     // In December
    menu.playtime.entries = entries;
    menu.playtime.count = 2;

    // The selected game and one next to it are gone when the list is finished. Both stay, and A opens the selected one.
    start(40);
    open_tab();
    CHECK(pages[0].rows[0].kind == ROW_CONTINUE && pages[0].rows[1].kind == ROW_TONIGHT);
    menu.actions.go_down = true;
    show_frames(1);
    menu.actions.go_right = true;
    show_frames(1);
    page_t before = pages[0];
    int game = selected_game();
    CHECK(before.selected == 1 && game == before.rows[1].shelf.games[1]);
    set_gone(before.rows[1].shelf.games[0]);
    set_gone(game);
    finish_list();
    show_frames(5);
    CHECK(memcmp(&before, &pages[0], sizeof(before)) == 0);
    menu.actions.enter = true;
    show_frames(1);
    CHECK(menu.next_mode == MENU_MODE_LOAD_ROM && atoi(strrchr(path_get(menu.load.rom_path), '/') + 1) == game + 1);

    // They go when the tab opens again. The rest stays, and so does another selected game.
    menu.next_mode = menu.mode = MENU_MODE_DISCOVER;
    pages[0].rows[1].selected = 2;
    open_tab();
    const shelf_t *tonight = home_shelf(ROW_TONIGHT);
    CHECK(tonight->count == 4 && !missing[tonight->games[0]] && !missing[tonight->games[1]]);
    CHECK(tonight->games[2] == before.rows[1].shelf.games[2] && selected_game() == tonight->games[2]);
    CHECK(home_shelf(ROW_MONTH));

    // The selected row stays the same one when another comes above it.
    row_kind_t kind = selected_row()->kind;
    set_row(&pages[0], ROW_CONTINUE, (shelf_t) { 0 });
    CHECK(selected_row()->kind == kind);
    open_tab();
    CHECK(pages[0].rows[0].kind == ROW_CONTINUE && selected_row()->kind == kind);

    // The first few games stay in their places, and others fill the row.
    start(2);
    menu.playtime.count = 0;
    open_tab();
    shelf_t first = *home_shelf(ROW_TONIGHT);
    CHECK(first.count == 2 && pages[0].selected == 0);
    finish_list();
    show_frames(3);
    CHECK(home_shelf(ROW_TONIGHT)->count == 4 && starts_with(home_shelf(ROW_TONIGHT), &first));
    CHECK(pages[0].count == 3 && home_shelf(ROW_NOT_PLAYED)->count == 12 && home_shelf(ROW_MONTH)->count == 12);
    CHECK(pages[0].selected == 0 && first_visible_row() == 0);

    // From one row with four games to all rows, with the selection unchanged.
    start(4);
    open_tab();
    CHECK(pages[0].count == 1 && home_shelf(ROW_TONIGHT)->count == 4);
    menu.actions.go_right = true;
    show_frames(1);
    row_t row = *selected_row();
    finish_list();
    show_frames(3);
    CHECK(pages[0].count == 3 && pages[0].selected == 0 && memcmp(&row, selected_row(), sizeof(row)) == 0);

    // With the last of two rows selected, a third one would scroll the page. It comes when the tab opens again.
    start(40);
    open_tab();
    CHECK(pages[0].count == 2);
    menu.actions.go_down = true;
    show_frames(1);
    game = selected_game();
    finish_list();
    show_frames(3);
    CHECK(pages[0].count == 2 && first_visible_row() == 0 && selected_game() == game);
    open_tab();
    CHECK(pages[0].count == 3 && selected_game() == game);

    // Few games, some of them played: "Not played yet" comes when the tab opens again.
    start(5);
    menu.playtime.count = 2;
    open_tab();
    CHECK(pages[0].count == 2 && !home_shelf(ROW_NOT_PLAYED));
    menu.actions.go_down = true;
    show_frames(1);
    publish(10);
    show_frames(3);
    CHECK(pages[0].count == 2);
    open_tab();
    CHECK(home_shelf(ROW_NOT_PLAYED) && selected_row()->kind == ROW_TONIGHT);
    menu.playtime.count = 0;

    // Without any game, all rows come at once.
    start(2);
    games[0].suggest = games[1].suggest = 0;
    open_tab();
    CHECK(is_empty(&pages[0]));
    finish_list();
    show_frames(3);
    CHECK(home_shelf(ROW_TONIGHT)->count == 4 && home_shelf(ROW_NOT_PLAYED) && home_shelf(ROW_MONTH));
    CHECK(pages[0].selected == 0 && selected_row()->kind == ROW_TONIGHT);

    // L still brings other games, and starts at the first.
    menu.actions.go_right = true;
    show_frames(1);
    first = *home_shelf(ROW_TONIGHT);
    menu.actions.lz_context = true;
    show_frames(1);
    CHECK(selected_row()->selected == 0 && !starts_with(home_shelf(ROW_TONIGHT), &first));

    // "More like this" stays too.
    path_free(menu.load.rom_path);
    menu.load.rom_path = path_init(menu.storage_prefix, "/1");
    games[0].similar[0] = 20;
    games[0].similar[1] = 21;
    discover_open_similar(&menu, NULL);
    menu.mode = MENU_MODE_SIMILAR;
    view_discover_deinit(&menu);
    view_similar_init(&menu);
    CHECK(selected_game() == 20);
    games[0].similar[0] = 30;
    set_gone(20);
    publish(GAMES);
    show_frames(3);
    CHECK(selected_game() == 20 && pages[1].rows[0].shelf.count == 2);

    view_discover_deinit(&menu);
    path_free(pages[1].game_path);
    path_free(menu.load.rom_path);
    return 0;
}
