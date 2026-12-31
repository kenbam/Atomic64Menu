#include "host.h"
#include "rdk.h"
#include "menu/path.h"
#include "menu/game_type.h"
#include "menu/genesis_header.h"

/* The page is built with a menu and a card that have only what it uses. */
#define CART_LOAD_H__
#define EMULATOR_PLACE_H__
#define FAVORITES_H__
#define GAME_NAME_H__
#define LAUNCH_RECORD_H__
#define PLAYER_START_H__
#define PLAYERS_H__
#define REMOTE_H__
#define SOUND_H__
#define TIME_TEXT_H__
#define VIRTUAL_PAK_H__
#define PAK_UI_H__
#define VIEWS_H__
#define BOOT_H__
#define SECTOR_CACHE_H__
#define UTILS_FS_H__
#define LOOK_H__
#define remote_page_opened(path)    ((void)(path))

typedef enum { MENU_MODE_HISTORY, MENU_MODE_LOAD_EMULATOR, MENU_MODE_ERROR, MENU_MODE_BOOT, MENU_MODE_OLDER_SAVES } menu_mode_t;
typedef enum {
    CART_LOAD_EMU_TYPE_NES, CART_LOAD_EMU_TYPE_SNES, CART_LOAD_EMU_TYPE_GAMEBOY, CART_LOAD_EMU_TYPE_GAMEBOY_COLOR,
    CART_LOAD_EMU_TYPE_SEGA_GENERIC_8BIT, CART_LOAD_EMU_TYPE_FAIRCHILD_CHANNELF, CART_LOAD_EMU_TYPE_GENESIS,
} cart_load_emu_type_t;
typedef enum { CART_LOAD_OK, CART_LOAD_ERR_EMU_NOT_FOUND } cart_load_err_t;
typedef enum { PAK_OK } pak_err_t;
typedef struct { char id[40]; bool has_nes_battery; const char *missing_chip; genesis_check_t genesis; bool has_genesis_save; } emulated_game_t;
typedef struct { int size; } game_save_t;
typedef struct { bool found; time_t when; } emulator_place_t;
typedef struct { int count; } save_history_t;
typedef struct { void *image; } component_boxart_t;
typedef struct { int64_t last_played; uint32_t total_seconds; } playtime_entry_t;
typedef struct {
    menu_mode_t mode, next_mode;
    const char *storage_prefix;
    int64_t current_time;
    int playtime;
    struct { bool enter, back, options, go_up, go_down; } actions;
    struct { bool emulator_file; } load_pending;
    struct { path_t *emulated_path; menu_mode_t back_mode; struct { const char *file; bool is_atomic, has_other, has_panel; } emulator; } load;
    struct { int device_type, tv_type; bool detect_cic_seed; void *cheat_list; } *boot_params;
} menu_t;
typedef struct {
    int row_selected;
    struct { const char *text; void (*action) (menu_t *menu, void *arg); } list[8];
} component_context_menu_t;
#define COMPONENT_CONTEXT_MENU_LIST_END { 0 }
#define GAME_NAME_LENGTH        (128)
#define PLAYER_NAME_LENGTH      (16)
#define RGBA32(...)             (0)
typedef struct { int x0, y0, x1, y1; } area_t;
typedef struct {
    int game;
    const char *title, *genre, *played, *chosen, *problem, *keys, *text, *place;
    bool is_favorite, is_emulated;
    cartridge_t cartridge;
    void *art;
    const char *const *buttons;
    int button_count, button_selected;
} look_game_t;
#define surface_t               int
#define ERROR_TEXT_GAME_MISSING "missing"
#define LAUNCH_RECORD_PROBLEM   "problem"
enum { STL_DEFAULT, STL_YELLOW, STL_RED, STL_GRAY, ALIGN_LEFT, ALIGN_RIGHT, VALIGN_TOP };
enum { BOXART_NEXT_TO_GAME = 3, BOXART_IN_METADATA = 12, BOXART_PLACES = 15 };
enum { BOOKKEEPING_TYPE_EMULATED, FLASHCART_SAVE_TYPE_NONE, BOOT_DEVICE_TYPE_ROM, BOOT_TV_TYPE_PASSTHROUGH };
#undef TICKS_READ
#define TICKS_READ()            (now)
#define TICKS_SINCE(start)      (now - (start))
#define TICKS_FROM_MS(ms)       (ms)

static uint32_t now;
static int frame_searches;              // Of folders, in this frame
static int search_ms;
static bool is_there, has_emulator, has_saves;
static int picture_place;               // One of BOXART_PLACES, or 0
static char shown[1024];                // The text of the last frame
static bool options_shown, was_loaded;
static int rows;
static component_boxart_t picture;
static bool has_look, was_older;
static look_game_t page;
static char page_text[200], first_button[20], page_place[48];

static void search (void) { frame_searches++; now += search_ms; }

static const char *missing_chip;
static genesis_check_t genesis;
static bool has_genesis_save;
static bool cart_load_read_emulated_game (menu_t *menu, emulated_game_t *game) {
    search();
    *game = (emulated_game_t) { .id = "1", .has_nes_battery = is_there, .missing_chip = missing_chip, .genesis = genesis, .has_genesis_save = has_genesis_save };
    return is_there;
}
static bool file_is_missing (const char *path) { search(); return !is_there; }
static bool goes_on;
static bool cart_load_emulator_find_problem (menu_t *menu, cart_load_emu_type_t type, char *text, size_t size) {
    search();
    if (!has_emulator) {
        snprintf(text, size, "NO EMULATOR");
    }
    return !has_emulator;
}
static bool is_atomic, has_other;
static void cart_load_choose_emulator (menu_t *menu, cart_load_emu_type_t type) {
    search();
    menu->load.emulator.is_atomic = is_atomic;
    menu->load.emulator.has_other = has_other;
}
static bool cart_load_neon64_has_autosave (menu_t *menu) { search(); return true; }
static bool cart_load_get_emulator_save (menu_t *menu, cart_load_emu_type_t type, const emulated_game_t *game, game_save_t *save) { CHECK(game->id[0]); return has_saves; }
static bool save_history_list (game_save_t *save, save_history_t *history) { search(); return true; }
static component_boxart_t *ui_components_boxart_init_file (const char *prefix, const char *path, int places) {
    CHECK(places == 1 || places == 2 || places == 4 || places == 8);
    search();
    return places == picture_place ? &picture : NULL;
}
static bool loaded_goes_on, has_place;
static emulator_place_t emulator_place_find (const char *id) { search(); return (emulator_place_t) { has_place, 1 }; }
#define emulator_place_stage(...)               (true)
#define time_text_date(when, year, out, size)   snprintf(out, size, "DATE")
static cart_load_err_t cart_load_emulator (menu_t *menu, cart_load_emu_type_t type, void (*progress) (float)) {
    was_loaded = true;
    loaded_goes_on = goes_on;
    return CART_LOAD_ERR_EMU_NOT_FOUND;
}
static void menu_show_error (menu_t *menu, char *text) { menu->next_mode = MENU_MODE_ERROR; }
static bool file_has_extensions (const char *path, const char *extensions[]) { return strcmp(strrchr(path, '.') + 1, extensions[0]) == 0; }

#define file_basename(path)                     (path)
#define game_name_from_file(name, out, size)    snprintf(out, size, "%s", name)
#define playtime_get_if_cached(...)             ((playtime_entry_t *)NULL)
#define time_text_last_played(last, now, out, size) snprintf(out, size, "Never played")
#define time_text_duration(...)                 ((void)0)
#define favorites_has(...)                      (false)
#define favorites_toggle(...)                   ((void)0)
#define older_saves_open(...)                   ((void)(was_older = true))
#define look_is_active()                        (has_look)
#define look_begin_screen(screen)               ((void)0)
#define look_draw_actions(...)                  ((void)0)
#define look_cartridge_height(cartridge)        (1.0f)
#define look_draw_cartridge(cartridge, x, bottom, width, ...) ((void)(width), (area_t) { 0 })
#define take_save_open(...)                     ((void)0)
#define take_save_is_possible(...)              (false)
#define cart_load_get_emulator_save_path        (0)
#define cart_load_convert_error_message(err)    ("")
#define cart_load_draw_end()                    ((void)0)
#define players_shown_name()                    ((const char *)NULL)
#define player_get_problem()                    (NULL)
#define virtual_pak_finish_before_launch(...)   (PAK_OK)
#define pak_error_text(err)                     ("")
#define launch_record(...)                      (true)
#define sector_cache_on_access(...)             ((void)0)
#define cart_load_stage_emulator_panel(...)     ((void)0)
#define flashcart_load_save(...)                ((void)0)
#define sound_play_effect(...)                  ((void)0)
#define canvas_begin(display)                   ((void)0)
#define canvas_show()                           ((void)0)
#define canvas_get_display()                    (NULL)
#define canvas_try_get_display()                (NULL)
#define ui_components_background_draw()         ((void)0)
#define ui_components_layout_draw()             ((void)0)
#define ui_components_title_draw(...)           ((void)0)
#define ui_components_launch_draw(progress, title, image) ((void)(image))
#define ui_components_boxart_draw(...)          ((void)0)
#define ui_components_boxart_free(...)          ((void)0)
#define ui_components_main_text_draw(style, align, valign, ...) ((void)snprintf(shown, sizeof(shown), __VA_ARGS__))
#define ui_components_actions_bar_text_draw(style, align, valign, ...) ((void)0)
#define ui_components_context_menu_init(menu)   ((void)0)
#define ui_components_context_menu_process(...) (false)
#define ui_components_context_menu_draw(...)    ((void)0)
static void ui_components_context_menu_show (component_context_menu_t *menu) {
    options_shown = true;
    for (rows = 0; menu->list[rows].text; rows++);
}

static void look_draw_game (const look_game_t *game) {
    page = *game;
    snprintf(page_text, sizeof(page_text), "%s", game->text);
    snprintf(page_place, sizeof(page_place), "%s", game->place ? game->place : "");
    snprintf(first_button, sizeof(first_button), "%s", game->button_count ? game->buttons[0] : "");
}

const char *suspend_get_obstacle (const char game_code[4], size_t rom_size) { return NULL; }
bool suspend_read_panel (void) { return true; }

#include "menu/views/load_emulator.c"

static menu_t menu;

static void open_page (const char *file) {
    path_free(menu.load.emulated_path);
    menu.load.emulated_path = path_create(file);
    menu.mode = menu.next_mode = MENU_MODE_LOAD_EMULATOR;
    was_loaded = options_shown = was_older = false;
    frame_searches = 0;
    view_load_emulator_init(&menu);
    CHECK(frame_searches == 0);     // The first picture doesn't wait for the card
}

static void frame (void) {
    frame_searches = 0;
    view_load_emulator_display(&menu, NULL);
    memset(&menu.actions, 0, sizeof(menu.actions));
}

int main (void) {
    // Lists only show a cartridge for what the page can start.
    for (size_t i = 0; i < sizeof(systems) / sizeof(systems[0]); i++) {
        char file[16];
        snprintf(file, sizeof(file), "game.%s", systems[i].extension);
        CHECK(game_type_get_system(file));
    }

    search_ms = 23;

    // Every search gets a frame of its own, and no line about the save is shown before the page knows that the game can start.
    for (picture_place = 0; picture_place <= 8; picture_place = picture_place ? picture_place * 2 : 1) {
        is_there = has_emulator = has_saves = true;
        open_page("game.nes");
        int frames = 0;
        for (; step != STEP_DONE; frames++) {
            CHECK(frames < 20);
            frame();
            CHECK(frame_searches <= 1);
            CHECK(!strstr(shown, "wait 10 seconds") || step > STEP_SAVE_HINT);
        }
        CHECK(strstr(shown, "wait 10 seconds") && can_start && has_older_saves);
        CHECK((boxart != NULL) == (picture_place != 0));
    }

    // On a small card this takes 7 frames, with one for each place of a picture.
    search_ms = 0;
    open_page("game.nes");
    for (int i = 0; i < 7; i++) {
        frame();
    }
    CHECK(step == STEP_DONE);
    search_ms = 23;

    // A button that comes early waits for what it needs.
    open_page("game.nes");
    menu.actions.enter = true;
    frame();
    CHECK(was_loaded);
    open_page("game.nes");
    menu.actions.options = true;
    frame();
    CHECK(options_shown && rows == 2);

    // Without the emulator the game doesn't start, however early the button comes.
    has_emulator = false;
    open_page("game.nes");
    menu.actions.enter = true;
    frame();
    CHECK(!was_loaded && strstr(shown, "NO EMULATOR") && !strstr(shown, "wait 10 seconds"));

    // The page of a look has no Play then, and says why.
    has_look = true;
    open_page("game.nes");
    while (step != STEP_DONE) frame();
    frame();
    CHECK(page.problem && strstr(page_text, "NO EMULATOR") && page.button_count == 1 && strcmp(first_button, "Older saves") == 0 && page.button_selected == 0);
    menu.actions.enter = true;
    frame();
    CHECK(was_older && !was_loaded);

    // Down goes to the older saves, and Play stays the first one.
    has_emulator = true;
    open_page("game.sfc");
    while (step != STEP_DONE) {
        frame();
        CHECK(!page.problem && (!page_text[0] || step > STEP_SAVE_HINT));
    }
    frame();
    CHECK(page.button_count == 2 && strcmp(first_button, "Play") == 0 && page.cartridge == CARTRIDGE_SNES && strstr(page_text, "RESET"));
    menu.actions.go_down = true;
    frame();
    CHECK(page.button_selected == 1);
    menu.actions.enter = true;
    frame();
    CHECK(was_older && !was_loaded);
    menu.actions.go_up = true;
    frame();
    menu.actions.enter = true;
    frame();
    CHECK(was_loaded);

    // A chip that the emulator doesn't have. Another version may have it, so the game can start.
    missing_chip = "SA-1";
    for (int i = 0; i < 2; i++, has_look = !has_look) {
        open_page("game.sfc");
        while (step != STEP_DONE) frame();
        frame();
        CHECK(!was_loaded && strstr(i ? shown : page_text, "SA-1") && (i || strcmp(first_button, "Start anyway") == 0));
        menu.actions.enter = true;
        frame();
        CHECK(was_loaded);
    }
    missing_chip = NULL;
    has_look = false;

    // The buttons and the way to save are those of the emulator that starts.
    for (int i = 0; i < 4; i++) {
        is_atomic = i & 1;
        has_other = i & 2;
        open_page("game.gb");
        while (step != STEP_DONE) {
            frame();
            CHECK(!strstr(shown, "Buttons") || step > STEP_EMULATOR);
        }
        frame();
        CHECK((strstr(shown, "Picture size") != NULL) == is_atomic && (strstr(shown, "Press Save") != NULL) == !is_atomic);
        CHECK((strstr(shown, is_atomic ? "Plays in Atomic64 Game Boy" : "Plays in gb64") != NULL) == has_other);
    }
    has_look = true;
    open_page("game.gb");
    while (step != STEP_DONE) frame();
    frame();
    CHECK(strstr(page_text, "back here. Atomic64 Game Boy has its own saves."));
    has_look = false;
    is_atomic = has_other = has_emulator = false;

    // Genesis: the keys, how to leave a game that has no save, and what stops a game before it starts.
    has_emulator = is_there = true;
    for (int i = 0; i < 4; i++) {
        static const char *names[] = { "game.md", "game.gen", "game.smd", "game.bin" };
        genesis = GENESIS_GAME;
        open_page(names[i]);
        while (step != STEP_DONE) frame();
        frame();
        CHECK(can_start && !problem[0] && strstr(shown, "Sega Genesis game") && strstr(shown, "Stick/D-pad") && strstr(shown, "Z, L, R") && strstr(shown, "Start"));
        CHECK(strstr(shown, "RESET brings you back here.") && !strstr(shown, "After a save"));
        menu.actions.enter = true;
        frame();
        CHECK(was_loaded);
    }
    has_genesis_save = true;
    genesis = GENESIS_GAME;
    open_page("game.md");
    while (step != STEP_DONE) frame();
    frame();
    CHECK(can_start && strstr(shown, "wait 10 seconds"));
    has_genesis_save = false;

    // A kept place: A goes on from it, and the beginning is one button further. Without a place nothing changes.
    for (int i = 0; i < 4; i++) {
        has_look = i & 1;
        has_place = i & 2;
        genesis = GENESIS_GAME;
        open_page("game.md");
        while (step != STEP_DONE) frame();
        frame();
        CHECK((strstr(has_look ? page_place : shown, "Saved DATE") != NULL) == has_place);
        CHECK(!has_look || (page.button_count == 2 + has_place && strcmp(first_button, has_place ? "Continue" : "Play") == 0));
        menu.actions.enter = true;
        frame();
        CHECK(was_loaded && loaded_goes_on == has_place);
        open_page("game.md");
        menu.actions.enter = true;          // Before the page knows
        frame();
        CHECK(was_loaded && loaded_goes_on == has_place);
        if (has_look) {
            open_page("game.md");
            while (step != STEP_DONE) frame();
            menu.actions.go_down = true;
            frame();
            menu.actions.enter = true;
            frame();
            CHECK(has_place ? was_loaded && !loaded_goes_on : was_older && !was_loaded);
        } else {
            open_page("game.md");
            menu.actions.options = true;
            frame();
            CHECK(options_shown && rows == 2 + has_place);
        }
    }
    has_place = has_look = false;
    for (int look = 0; look < 2; look++) {
        has_look = look;
        genesis = GENESIS_TOO_LARGE;
        open_page("game.gen");
        menu.actions.enter = true;          // Before the page knows
        frame();
        CHECK(!can_start && !was_loaded && strstr(look ? page_text : shown, "too large") && strstr(look ? page_text : shown, "up to 4 MB"));
        CHECK(!look || (page.problem && page.button_count == 1 && strcmp(first_button, "Older saves") == 0));
        genesis = GENESIS_NOT_A_GAME;
        open_page("game.smd");
        while (step != STEP_DONE) frame();
        frame();
        CHECK(!can_start && strstr(look ? page_text : shown, "isn't a Genesis game"));
        menu.actions.enter = true;
        frame();
        CHECK(!was_loaded);
    }
    has_look = false;
    // Markdown and other files are not games: the existing text, and no page
    for (int i = 0; i < 2; i++) {
        genesis = GENESIS_NOT_A_GAME;
        open_page(i ? "README.bin" : "README.md");
        frame();
        CHECK(menu.next_mode == MENU_MODE_ERROR && step == STEP_DONE && !was_loaded);
    }
    // Without the emulator that comes first
    genesis = GENESIS_TOO_LARGE;
    has_emulator = false;
    open_page("game.md");
    while (step != STEP_DONE) frame();
    frame();
    CHECK(!can_start && strstr(shown, "NO EMULATOR") && !strstr(shown, "too large"));
    genesis = GENESIS_GAME;
    is_there = false;

    // The game is gone.
    is_there = false;
    for (int i = 0; i < 3; i++) {
        open_page("game.sfc");
        menu.actions.enter = i == 1;
        menu.actions.options = i == 2;
        frame();
        CHECK(menu.next_mode == MENU_MODE_ERROR && !was_loaded && !options_shown && step == STEP_DONE);
    }

    path_free(menu.load.emulated_path);
    return 0;
}
