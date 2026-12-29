// What the buttons do in the search, and which game A opens.
#include "host.h"
#include "menu/menu_state.h"
#include "menu/name_match.h"
#include "menu/path.h"
#include "menu/library_index.h"
#include "menu/library_check.h"
#include "menu/game_name.h"
#include "menu/game_type.h"
#include "utils/fs.h"

// Nothing is drawn here.
#define BROWSER_ENTRY_H__
#define BROWSER_GRID_H__
#define DISCOVER_SHELVES_H__
#define FONTS_H__
#define LOOK_H__
#define SOUND_H__
#define UI_COMPONENTS_H__
#define COMPONENTS_CONSTANTS_H__
#define VIEWS_H__
#define TV_PAL                      0
#define get_tv_type()               1
#define DISCOVER_PLAYED_SECONDS     (600)
#define VISIBLE_AREA_X0             (32)
#define VISIBLE_AREA_X1             (608)
#define VISIBLE_AREA_Y0             (24)
#define VISIBLE_AREA_WIDTH          (576)
#define TEXT_MARGIN_HORIZONTAL      (10)
#define TAB_HEIGHT                  (20)
#define BORDER_THICKNESS            (4)
#define DISPLAY_HEIGHT              (480)
#define ui_components_box_draw(...)     ((void)0)
#define ui_components_list_draw(y, count, selected, get_row, menu)  ((void)(get_row))
#define ui_components_actions_bar_text_draw(style, align, valign, format, ...)  printf_check(format, __VA_ARGS__)
#define ui_components_list_bar_color(on)    (0)
#define look_has_selection()            (false)
#define look_draw_selection(...)        ((void)0)
#define look_draw_query(...)            ((void)0)
#define look_dialog_selected_style()    (0)
#define canvas_text(...)                ((void)0)
#define sound_play_effect(effect)       ((void)0)
#define browser_grid_leave(...)         ((void)0)
#define browser_entry_get_row(...)      ((void)0)
#define browser_entry_is_in_library(...)    (false)
typedef int menu_font_style_t;
typedef int rdpq_align_t;
typedef struct { int style_id, width, height, align, line_spacing; bool disable_aa_fix; int16_t *tabstops; } rdpq_textparms_t;
typedef struct { char text[128], note[64], detail[64]; } list_row_t;
enum { STL_DEFAULT, STL_GRAY, STL_YELLOW, STL_ORANGE, ALIGN_LEFT, ALIGN_RIGHT, VALIGN_TOP };
__attribute__((format(printf, 1, 2))) static void printf_check(const char *format, ...) { }

static const struct { const char *path, *title; int best; } games[] = {
    { "N64/Banjo-Kazooie (USA).z64", "Banjo-Kazooie", 0 },
    { "N64/Mario Kart 64 (USA).z64", "Mario Kart 64", 1 },
    { "N64/Mario Kart 64 (Europe).z64", "Mario Kart 64", 1 },
    { "N64/Pilotwings 64 (USA).z64", "Pilotwings 64", 3 },
    { "N64/Buzz Lightyear (USA).z64", "Buzz Lightyear", 4 },
    { "N64/Super Mario 64 (USA).z64", "Super Mario 64", 5 },
};
#define GAMES   ((int)(sizeof(games) / sizeof(games[0])))

static int opened = -1;
static uint32_t ticks = 100;
static bool missing[GAMES];
static int missing_games = 0;

static bool browser_entry_is_game(const entry_t *entry) { return false; }
static int discover_find_game(const char *path, const char *id) { return -1; }
static void discover_open_game(menu_t *menu, int game) { opened = game; }

#include "menu/browser_search.c"

int library_index_count(void) { return GAMES; }
const char *library_index_text(uint32_t offset) { return offset % 2 ? games[offset / 2].title : games[offset / 2].path; }
const library_game_t *library_index_get(int game) {
    static library_game_t info[GAMES];
    info[game] = (library_game_t) { .path = game * 2, .title = game * 2 + 1, .best = games[game].best, .game_code = "NXXE" };
    return &info[game];
}
void library_index_tell_apart(int game, bool in_brackets, char *text, size_t size) { }
bool library_check_is_missing(int game) { return missing[game]; }
int library_check_missing_count(void) { return missing_games; }
playtime_entry_t *playtime_get_if_cached(playtime_db_t *db, const char *path) { return NULL; }
uint32_t ui_clock_ticks(void) { return ticks; }
bool menu_is_tab(menu_mode_t mode) { return mode == MENU_MODE_BROWSER || mode == MENU_MODE_HISTORY; }
bool actions_any(const menu_t *menu) {
    static const typeof(menu->actions) none;
    return memcmp(&menu->actions, &none, sizeof(none)) != 0;
}
uint64_t get_ticks_us(void) { return 0; }

static menu_t menu;

/** One frame. Returns whether the search used the buttons, or else the list behind it gets them. */
#define PRESS(button) ({ \
    memset(&menu.actions, 0, sizeof(menu.actions)); \
    menu.actions.button = true; \
    bool used = browser_search_process(&menu); \
    memset(&menu.actions, 0, sizeof(menu.actions)); \
    used; \
})

static void wait(int frames) {
    memset(&menu.actions, 0, sizeof(menu.actions));
    for (int i = 0; i < frames; i++) {
        CHECK(browser_search_process(&menu));
        ticks++;
    }
}

/** Put the cursor on a letter and press A. */
static void type(char letter) {
    for (key_row = 0; !strchr(keys[key_row], letter); key_row++) {
    }
    key_column = strchr(keys[key_row], letter) - keys[key_row];
    CHECK(is_key_lit(key_row, key_column));
    CHECK(PRESS(enter));
    wait(2);
}

static void open_search(const char *text) {
    browser_search_close();
    browser_search_open(&menu, MENU_MODE_BROWSER);
    wait(2);
    CHECK(result_count == GAMES && !in_results);
    for (; *text; text++) {
        type(*text);
    }
    opened = -1;
}

int main(void) {
    menu.storage_prefix = "sd:/";

    // One game is left: A opens it.
    open_search("P");
    CHECK(result_count == 1 && in_results);
    wait(20);
    CHECK(PRESS(enter) && opened == 3);

    // The second press of a double letter opens nothing, and the list of files must not get it either.
    open_search("BU");
    CHECK(in_results && opened == -1);
    CHECK(PRESS(enter) && opened == -1 && in_results && !strcmp(query, "BU"));
    wait(DOUBLE_TICKS);
    CHECK(PRESS(enter) && opened == 4);

    // Deleting selects nothing.
    open_search("BU");
    CHECK(in_results);
    CHECK(PRESS(back) && !in_results && !strcmp(query, "BU"));
    CHECK(PRESS(back) && !strcmp(query, "B"));
    wait(20);
    CHECK(!in_results && result_count == 2);

    // Two versions of a game count as one, and the one to suggest is first.
    open_search("KAR");
    CHECK(result_count == 2 && in_results);
    wait(20);
    CHECK(PRESS(go_down) && in_results && selected == 1);
    CHECK(PRESS(go_down) && in_results && selected == 1);
    CHECK(PRESS(go_up) && PRESS(enter) && opened == 1);

    // Several games: A goes on typing, R goes to the games.
    open_search("KA");
    CHECK(result_count == 3 && !in_results);
    CHECK(PRESS(options) && in_results);
    CHECK(PRESS(enter) && opened >= 0);

    // Games turn out to be gone while the results are on the screen. The selected one stays, and A opens it.
    open_search("KA");
    CHECK(PRESS(options) && PRESS(go_down) && in_results && selected == 1);
    int before = results[1];
    missing[results[0]] = true;
    missing_games = 1;
    wait(3);
    CHECK(result_count == 2 && results[selected] == before);
    missing[before] = true;
    missing_games = 2;
    wait(3);
    CHECK(result_count == 2 && results[selected] == before);
    CHECK(PRESS(enter) && opened == before);
    // The menu said that it is gone. A does nothing until the other results are on the screen.
    opened = -1;
    CHECK(PRESS(enter) && opened == -1 && in_results);
    CHECK(result_count == 1 && results[0] != before);
    CHECK(PRESS(enter) && opened == results[0]);

    // It was the only one, so A must not type a letter either.
    memset(missing, 0, sizeof(missing));
    missing_games = 0;
    open_search("P");
    wait(20);
    missing[results[0]] = true;
    missing_games = 1;
    CHECK(PRESS(enter) && opened == 3);
    opened = -1;
    CHECK(PRESS(enter) && opened == -1 && result_count == 0 && !strcmp(query, "P"));
    memset(missing, 0, sizeof(missing));
    missing_games = 0;

    // Up, down, left, right, R and B lead from the only game back to the letters.
    for (int i = 0; i < 6; i++) {
        open_search("P");
        CHECK(in_results);
        CHECK(i == 0 ? PRESS(go_up) : i == 1 ? PRESS(go_down) : i == 2 ? PRESS(go_left) : i == 3 ? PRESS(go_right)
            : i == 4 ? PRESS(options) : PRESS(back));
        CHECK(!in_results && !strcmp(query, "P") && opened == -1);
        type('I');
        CHECK(!strcmp(query, "PI") && in_results);
    }

    // B on an empty line closes it, and so does Start.
    open_search("");
    CHECK(PRESS(back) && !browser_search_is_active() && !PRESS(enter));
    open_search("KA");
    CHECK(PRESS(settings) && !browser_search_is_active());

    // The system of a game stands before its version.
    char version[16] = "Europe";
    game_type_add_system("sd:/a/Game (Europe).SMC", version, sizeof(version));
    CHECK(!strcmp(version, "SNES Europe"));
    version[0] = '\0';
    game_type_add_system("sd:/a.gb/Game.gbc", version, sizeof(version));
    CHECK(!strcmp(version, "GBC"));
    game_type_add_system("sd:/a/Game.z64", version, sizeof(version));
    CHECK(!strcmp(version, "GBC"));

    // A folder can be named after one, in whole words.
    CHECK(game_type_get_folder_system("Sega Master System (Europe)")->cartridge == CARTRIDGE_MASTER_SYSTEM);
    CHECK(game_type_get_folder_system("Mega Drive")->cartridge == CARTRIDGE_GENESIS);
    CHECK(game_type_get_folder_system("game boy")->cartridge == CARTRIDGE_GAME_BOY);
    CHECK(game_type_get_folder_system("Game Boy Color - A to E")->cartridge == CARTRIDGE_GAME_BOY_COLOR);
    CHECK(game_type_get_folder_system("SNES")->cartridge == CARTRIDGE_SNES);
    CHECK(game_type_get_folder_system("Super NES")->cartridge == CARTRIDGE_SNES);
    CHECK(!game_type_get_folder_system("Game Boy Advance"));
    CHECK(!game_type_get_folder_system("N64 - USA") && !game_type_get_folder_system("Happiness") && !game_type_get_folder_system("GBA"));

    free(sorted_games);
    free(file_names);
    return 0;
}
