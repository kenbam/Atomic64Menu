#include "../cart_load.h"
#include "../emulator_place.h"
#include "../favorites.h"
#include "../game_name.h"
#include "../game_type.h"
#include "../genesis_header.h"
#include "../launch_record.h"
#include "../look.h"
#include "boot/boot.h"
#include "flashcart/sector_cache.h"
#include "suspend/suspend.h"
#include "utils/fs.h"
#include "utils/utils.h"
#include "../player_start.h"
#include "../players.h"
#include "../remote.h"
#include "../sound.h"
#include "../time_text.h"
#include "../ui_components/constants.h"
#include "../virtual_pak.h"
#include "pak_ui.h"
#include "views.h"


#define LOAD_SLICE_MS   (8)     // Per frame

#define RESET_HINT      "RESET brings you back here."
#define SAVED_HINT      "After a save, wait 10 seconds.\nThen " RESET_HINT
#define SHORT_SAVED_HINT "After a save, wait 10 seconds, then RESET."     // With a place there is less room
#define GAME_BOY_HINT   "Press Save, then wait 10 seconds.\n" RESET_HINT

typedef struct {
    const char *extension;
    cart_load_emu_type_t emulator;
    const char *keys;           /**< What isn't as on its own controller, or NULL */
    const char *save_hint;
} emulation_t;

/** The defaults of gb64. They can be changed in its menu. */
#define GAME_BOY_KEYS   "Z: Select\nC▼: Save  C▲: Load\nC◀: Emulator menu"
#define ATOMIC_KEYS     "Z: Select\nR: Picture size"
#define GENESIS_MB_TEXT_(n) #n
#define GENESIS_MB_TEXT_EXPAND(n) GENESIS_MB_TEXT_(n)
#define GENESIS_MB_TEXT GENESIS_MB_TEXT_EXPAND(GENESIS_MAX_MB)
#define GENESIS_KEYS    "Stick/D-pad: Move\nA: Button C  B: Button B\nZ, L, R: Button A\nStart: Start\nZ + R + Start: Save here"

#define NES_KEYS        "Z: Select\nL + R: Emulator menu"
#define NES_PANEL_KEYS  NES_KEYS "\nR + Z + Start: Exit"

static const emulation_t systems[] = {
    { "nes", CART_LOAD_EMU_TYPE_NES, NES_KEYS, RESET_HINT },
    { "sfc", CART_LOAD_EMU_TYPE_SNES, "C◀: Y  C▲: X\nC▼: B  C▶: A\nA: Start  B: Select\nStart: Emulator settings", SAVED_HINT },
    { "smc", CART_LOAD_EMU_TYPE_SNES, "C◀: Y  C▲: X\nC▼: B  C▶: A\nA: Start  B: Select\nStart: Emulator settings", SAVED_HINT },
    { "gb", CART_LOAD_EMU_TYPE_GAMEBOY, GAME_BOY_KEYS, GAME_BOY_HINT },
    { "gbc", CART_LOAD_EMU_TYPE_GAMEBOY_COLOR, GAME_BOY_KEYS, GAME_BOY_HINT },
    { "sms", CART_LOAD_EMU_TYPE_SEGA_GENERIC_8BIT, "A: Button 1  B: Button 2\nZ: Pause\nZ + C▶: Emulator settings", SAVED_HINT },
    { "gg", CART_LOAD_EMU_TYPE_SEGA_GENERIC_8BIT, "A: Button 1  B: Button 2\nZ + C▶: Emulator settings", SAVED_HINT },
    { "sg", CART_LOAD_EMU_TYPE_SEGA_GENERIC_8BIT, "A: Button 1  B: Button 2\nZ: Pause\nZ + C▶: Emulator settings", SAVED_HINT },
    { "chf", CART_LOAD_EMU_TYPE_FAIRCHILD_CHANNELF, NULL, RESET_HINT },
    { "md", CART_LOAD_EMU_TYPE_GENESIS, GENESIS_KEYS, RESET_HINT },
    { "gen", CART_LOAD_EMU_TYPE_GENESIS, GENESIS_KEYS, RESET_HINT },
    { "smd", CART_LOAD_EMU_TYPE_GENESIS, GENESIS_KEYS, RESET_HINT },
    { "bin", CART_LOAD_EMU_TYPE_GENESIS, GENESIS_KEYS, RESET_HINT },
};

/** What the page reads from the card, in this order. */
typedef enum {
    STEP_GAME,
    STEP_EMULATOR,
    STEP_PROBLEM,
    STEP_SAVE_HINT,
    STEP_BOXART,
    STEP_SAVES,
    STEP_OLDER_SAVES,
    STEP_PLACE,
    STEP_DONE,
} step_t;

static step_t step = STEP_DONE;
static int boxart_place;                // One of BOXART_PLACES
static const emulation_t *console;
static const game_system_t *made_for;
static emulated_game_t game;
static char title[GAME_NAME_LENGTH];
static game_save_t game_save;
static bool saves;               // The emulator
static bool has_older_saves;
static emulator_place_t place;          // Where the emulator goes on
static bool goes_on;                    // The game that loads does
static const char *save_hint;
static const char *keys;                // NULL until the emulator is known
static const char *one_of_two;          // The emulator, if the card has another one with other saves
static int button_selected;             // On the page of a look
static enum { BUTTON_CONTINUE, BUTTON_START, BUTTON_OLDER_SAVES } buttons[3];
static int button_count;
static char played[96];
static bool was_played;
static char problem[160];               // What is missing, or empty
static bool can_start;
static component_boxart_t *boxart;

static void write_played (menu_t *menu, const char *path) {
    const playtime_entry_t *entry = playtime_get_if_cached(&menu->playtime, path);
    was_played = entry && entry->last_played > 0;
    time_text_last_played(was_played ? entry->last_played : 0, menu->current_time, played, sizeof(played));
    if (entry && entry->total_seconds > 0) {
        char total[24];
        time_text_duration(entry->total_seconds, total, sizeof(total));
        snprintf(played + strlen(played), sizeof(played) - strlen(played), ", %s", total);
    }
}

static bool can_keep_place (void) {
    return console->emulator == CART_LOAD_EMU_TYPE_GENESIS;
}

/** Without an Expansion Pak there is no room for it. */
static bool can_have_panel (menu_t *menu) {
    return menu->load.emulator.has_panel && !suspend_get_obstacle("\0\0\0", 0);
}

/** Returns true if it needs another step of the same kind. */
static bool run_step (menu_t *menu) {
    char *path = path_get(menu->load.emulated_path);
    switch (step) {
        case STEP_GAME:
            if (!cart_load_read_emulated_game(menu, &game) && file_is_missing(path)) {
                menu_show_error(menu, ERROR_TEXT_GAME_MISSING);
                step = STEP_DONE;
            } else if (game.genesis == GENESIS_NOT_A_GAME && (strcmp(console->extension, "md") == 0 || strcmp(console->extension, "bin") == 0)) {
                // Markdown or any other file
                menu_show_error(menu, "This game can't be played here.");
                step = STEP_DONE;
            }
            break;
        case STEP_EMULATOR:
            cart_load_choose_emulator(menu, console->emulator);
            keys = console->keys;
            if (console->emulator == CART_LOAD_EMU_TYPE_NES && can_have_panel(menu)) {
                keys = NES_PANEL_KEYS;
            }
            if (menu->load.emulator.is_atomic) {
                keys = ATOMIC_KEYS;
                save_hint = SAVED_HINT;
            }
            if (menu->load.emulator.has_other) {
                one_of_two = menu->load.emulator.is_atomic ? "Atomic64 Game Boy" : "gb64";
            }
            break;
        case STEP_PROBLEM:
            can_start = !cart_load_emulator_find_problem(menu, console->emulator, problem, sizeof(problem));
            if (can_start && game.missing_chip) {
                snprintf(problem, sizeof(problem), "The emulator can't run games with the %s chip %s.\nIf the screen stays black, " RESET_HINT,
                    game.missing_chip, strcmp(game.missing_chip, "Cx4") == 0 ? "without an Expansion Pak" : "yet");
            }
            if (can_start && game.genesis != GENESIS_GAME) {
                can_start = false;
                snprintf(problem, sizeof(problem), "%s", game.genesis == GENESIS_TOO_LARGE
                    ? "This game is too large.\nThe Genesis emulator plays games of up to " GENESIS_MB_TEXT " MB."
                    : "This isn't a Genesis game.\nThe file may be damaged, or it is for another console.");
            }
            break;
        case STEP_SAVE_HINT:
            if (console->emulator == CART_LOAD_EMU_TYPE_NES && game.has_nes_battery) {
                save_hint = cart_load_neon64_has_autosave(menu)
                    ? SAVED_HINT
                    : "To save, hold L and R and choose Save.\nAfter 5 seconds, " RESET_HINT;
            }
            if (console->emulator == CART_LOAD_EMU_TYPE_GENESIS && game.has_genesis_save) {
                save_hint = SAVED_HINT;
            }
            break;
        case STEP_BOXART:
            // Each place is another search of a folder
            boxart = ui_components_boxart_init_file(menu->storage_prefix, path, boxart_place);
            boxart_place <<= 1;
            return !boxart && (boxart_place & BOXART_PLACES);
        case STEP_SAVES:
            saves = cart_load_get_emulator_save(menu, console->emulator, &game, &game_save);
            break;
        case STEP_OLDER_SAVES: {
            save_history_t history;
            has_older_saves = saves && save_history_list(&game_save, &history);
            break;
        }
        case STEP_PLACE:
            if (can_keep_place()) {
                place = emulator_place_find(game.id);
                // Its button comes in front of the others
                button_selected += place.found && button_selected > 0;
                if (place.found && strcmp(save_hint, SAVED_HINT) == 0) {
                    save_hint = SHORT_SAVED_HINT;
                }
            }
            break;
        case STEP_DONE:
            break;
    }
    return false;
}

static void continue_page (menu_t *menu) {
    if (step != STEP_DONE && !run_step(menu) && step != STEP_DONE) {
        step++;
    }
}

/** At least one step, and more while they are short. A search in a folder with thousands of games takes 20 ms and more, so each place for a picture gets a frame. */
static void continue_page_for_frame (menu_t *menu) {
    uint32_t start = TICKS_READ();
    do {
        continue_page(menu);
    } while (step != STEP_DONE && step != STEP_BOXART && TICKS_SINCE(start) < TICKS_FROM_MS(LOAD_SLICE_MS));
}

/** For a button that needs all of the page. Returns false if the game is missing. */
static bool finish_page (menu_t *menu) {
    while (step != STEP_DONE) {
        continue_page(menu);
    }
    return menu->next_mode == MENU_MODE_LOAD_EMULATOR;
}

static void toggle_favorite (menu_t *menu, void *arg) {
    favorites_toggle(menu, path_get(menu->load.emulated_path));
}

static void open_older_saves (menu_t *menu, void *arg) {
    older_saves_open(menu, &game_save, title, MENU_MODE_LOAD_EMULATOR);
}

static void open_take_save (menu_t *menu, void *arg) {
    take_save_open(menu, cart_load_get_emulator_save_path, &game_save, title, MENU_MODE_LOAD_EMULATOR);
}

static void start (menu_t *menu, void *arg) {
    goes_on = false;
    menu->load_pending.emulator_file = true;
}

static component_context_menu_t options_menu = { .row_selected = -1, .list = {
    { .action = toggle_favorite },
    [4] = COMPONENT_CONTEXT_MENU_LIST_END,
}};

static void open_options (menu_t *menu) {
    options_menu.list[0].text = favorites_has(menu, path_get(menu->load.emulated_path)) ? "Remove from favorites" : "Add to favorites";
    int row = 1;
    if (place.found && can_start && !look_is_active()) {
        options_menu.list[row].text = "Start from the beginning";
        options_menu.list[row++].action = start;
    }
    if (has_older_saves && !look_is_active()) {
        options_menu.list[row].text = "Older saves";
        options_menu.list[row++].action = open_older_saves;
    }
    if (saves && take_save_is_possible(menu, cart_load_get_emulator_save_path)) {
        options_menu.list[row].text = "Take a save from...";
        options_menu.list[row++].action = open_take_save;
    }
    options_menu.list[row].text = NULL;
    ui_components_context_menu_init(&options_menu);
    ui_components_context_menu_show(&options_menu);
    sound_play_effect(SFX_SETTING);
}

/** What the page of a look has now. */
static void find_buttons (void) {
    button_count = 0;
    if (place.found && can_start) {
        buttons[button_count++] = BUTTON_CONTINUE;
    }
    if (can_start || step <= STEP_PROBLEM) {
        buttons[button_count++] = BUTTON_START;
    }
    if (has_older_saves) {
        buttons[button_count++] = BUTTON_OLDER_SAVES;
    }
    button_selected = MAX(MIN(button_selected, button_count - 1), 0);
}

static void format_place (char *out, size_t size) {
    out[0] = '\0';
    if (place.found) {
        char date[32] = "";
        struct tm tm;
        if (place.when) {
            time_text_date(localtime_r(&place.when, &tm), false, date, sizeof(date));
        }
        snprintf(out, size, "Saved%s%s", date[0] ? " " : " place", date);
    }
}

static void process (menu_t *menu) {
    if (ui_components_context_menu_process(menu, &options_menu)) {
        return;
    }

    if ((menu->actions.enter || menu->actions.options) && !finish_page(menu)) {
        return;
    }

    bool is_page = look_is_active();
    find_buttons();
    if (is_page && (menu->actions.go_up || menu->actions.go_down)) {
        int selected = button_selected + (menu->actions.go_down ? 1 : -1);
        if (selected >= 0 && selected < button_count) {
            button_selected = selected;
            sound_play_effect(SFX_CURSOR);
        }
    }

    if (menu->actions.enter && is_page && button_count > 0 && buttons[button_selected] == BUTTON_OLDER_SAVES) {
        sound_play_effect(SFX_ENTER);
        open_older_saves(menu, NULL);
    } else if (menu->actions.enter && !can_start) {
        sound_play_effect(SFX_ERROR);
    } else if (menu->actions.enter) {
        sound_play_effect(SFX_ENTER);
        goes_on = place.found && !(is_page && button_count > 0 && buttons[button_selected] == BUTTON_START);
        menu->load_pending.emulator_file = true;
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = menu->load.back_mode;
    } else if (menu->actions.options) {
        open_options(menu);
    }
}

/** Empty until the page knows that the game can start and how it saves. */
static const char *get_save_hint (void) {
    return can_start && step > STEP_SAVE_HINT && !problem[0] ? save_hint : "";
}

/** With the design of a look. */
static void draw_page (menu_t *menu) {
    char player[PLAYER_NAME_LENGTH + 16] = "", text[sizeof(problem)];
    if (get_save_hint()[0] && one_of_two) {
        snprintf(text, sizeof(text), "%s\n%s has its own saves.", get_save_hint(), one_of_two);
    } else {
        snprintf(text, sizeof(text), "%s", problem[0] ? problem : get_save_hint());
    }
    for (char *at = text; (at = strchr(at, '\n')); *at = ' ');
    if (players_shown_name()) {
        snprintf(player, sizeof(player), "Playing as %s", players_shown_name());
    }
    bool shows_play = can_start || step <= STEP_PROBLEM;
    find_buttons();
    const char *names[] = {
        [BUTTON_CONTINUE] = "Continue",
        [BUTTON_START] = place.found ? "Start from the beginning" : game.missing_chip ? "Start anyway" : "Play",
        [BUTTON_OLDER_SAVES] = "Older saves",
    };
    const char *texts[sizeof(buttons) / sizeof(buttons[0])];
    for (int i = 0; i < button_count; i++) {
        texts[i] = names[buttons[i]];
    }
    char kept[48];
    format_place(kept, sizeof(kept));
    look_draw_game(&(look_game_t) {
        .game = -1,
        .is_emulated = true,
        .title = title,
        .genre = made_for->name,
        .played = was_played ? played : "",
        .chosen = player,
        .is_favorite = favorites_has(menu, path_get(menu->load.emulated_path)),
        .problem = shows_play ? NULL : text,
        .keys = keys,
        .text = text,
        .cartridge = made_for->cartridge,
        .art = boxart ? boxart->image : NULL,
        .place = shows_play ? kept : NULL,
        .buttons = texts,
        .button_count = button_count,
        .button_selected = button_selected,
    });
    look_draw_actions(button_count ? "A: Choose|B: Back" : "B: Back");
    look_draw_actions("R: Options");
}

/** "C◀: Y  C▲: X" as text in two columns */
static void format_keys (const char *keys, char *text, size_t size) {
    size_t used = 0;
    int column = 0;
    text[0] = '\0';
    while (*keys && used < size) {
        const char *name = keys + strcspn(keys, ":") + 2;
        size_t length = strcspn(name, "\n"), gap = strstr(name, "  ") ? (size_t)(strstr(name, "  ") - name) : length;
        length = MIN(length, gap);
        int letters = length;
        for (const char *at = keys; at < name; at++) {
            letters += (*at & 0xC0) != 0x80;        // The arrows have more than one byte.
        }
        used += snprintf(text + used, size - used, "^%02X%.*s^%02X %.*s", STL_YELLOW, (int)(name - keys - 2), keys, STL_DEFAULT, (int)length, name);
        keys = name + length;
        bool is_end = *keys != ' ';
        if (used < size) {
            used += snprintf(text + used, size - used, "%*s", is_end || column ? 0 : 18 - letters, "");
        }
        column = !is_end;
        if (is_end && *keys && used < size) {
            used += snprintf(text + used, size - used, "\n");
        }
        keys += strspn(keys, " \n");
    }
}

/** Classic */
static void draw_text (menu_t *menu) {
    const char *player = players_shown_name();
    char keys_text[256] = "", emulator[96] = "", kept[48];
    format_place(kept, sizeof(kept));
    if (get_save_hint()[0] && one_of_two) {
        snprintf(emulator, sizeof(emulator), "\n\nPlays in %s.\nEach emulator has its own saves.", one_of_two);
    }
    if (can_start && keys) {
        format_keys(keys, keys_text, sizeof(keys_text));
    }
    ui_components_layout_draw();
    ui_components_title_draw(title);
    ui_components_main_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "\n"
        "\n"
        "%s game\n%s%s%s%s%s%s\n\n^%02X%s%s%s%s^%02X%s%s^%02X%s%s",
        made_for->name, played, player ? "\nPlaying as " : "", player ? player : "",
        favorites_has(menu, path_get(menu->load.emulated_path)) ? "\nOne of your favorites" : "", kept[0] ? "\n" : "", kept,
        can_start || step <= STEP_PROBLEM ? STL_YELLOW : STL_RED, problem, problem[0] ? "\n\n" : "", keys_text[0] ? "Buttons\n" : "", keys_text,
        STL_YELLOW, keys_text[0] ? "\n\n" : "", get_save_hint()[0] ? "Saving and leaving\n" : "",
        STL_DEFAULT, get_save_hint(), emulator
    );
    if (boxart) {
        ui_components_boxart_draw(boxart);
    } else if (step == STEP_DONE && made_for->cartridge) {
        float width = MIN(0.8f * BOXART_WIDTH, 0.8f * BOXART_HEIGHT / look_cartridge_height(made_for->cartridge));
        look_draw_cartridge(made_for->cartridge, BOXART_X + (BOXART_WIDTH / 2), BOXART_Y + BOXART_HEIGHT, width, RGBA32(0, 0, 0, 0), RGBA32(240, 238, 230, 255));
    }
    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "^%02XA: %s\n"
        "^%02XB: Back",
        can_start || step <= STEP_PROBLEM ? STL_DEFAULT : STL_GRAY, place.found ? "Continue" : game.missing_chip ? "Start anyway" : "Play", STL_DEFAULT
    );
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "\nR: Options");
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    if (!menu->load_pending.emulator_file) {
        look_begin_screen(LOOK_GAME);
    }
    ui_components_background_draw();

    if (menu->load_pending.emulator_file) {
        ui_components_launch_draw(0.0f, title, boxart ? boxart->image : NULL);
    } else {
        if (look_is_active()) {
            draw_page(menu);
        } else {
            draw_text(menu);
        }
        ui_components_context_menu_draw(&options_menu);
    }

    canvas_show();
}

static void draw_progress (float progress) {
    surface_t *d = (progress >= 1.0f) ? canvas_get_display() : canvas_try_get_display();

    if (d) {
        canvas_begin(d);

        ui_components_background_draw();

        ui_components_launch_draw(progress, title, boxart ? boxart->image : NULL);

        canvas_show();
    }
}

static void load (menu_t *menu) {
    if (player_get_problem()) {
        menu_show_error(menu, (char *)player_get_problem());
        return;
    }
    pak_err_t pak_err = virtual_pak_finish_before_launch(menu->current_time, pak_ui_progress);
    if (pak_err != PAK_OK) {
        menu_show_error(menu, (char *)pak_error_text(pak_err));
        return;
    }
    bool in_game_panel = can_have_panel(menu) && suspend_read_panel();
    cart_load_err_t err = cart_load_emulator(menu, console->emulator, draw_progress);

    if (err == CART_LOAD_ERR_EMU_NOT_FOUND) {
        char text[128];
        snprintf(text, sizeof(text), "The emulator for this game is missing.\n\nCopy %s to /menu/emulators.", menu->load.emulator.file);
        menu_show_error(menu, text);
        return;
    }
    if (err != CART_LOAD_OK) {
        menu_show_error(menu, cart_load_convert_error_message(err));
        return;
    }

    if (can_keep_place() && !emulator_place_stage(game.id, goes_on, menu->current_time) && goes_on) {
        sector_cache_on_access(NULL);
        flashcart_load_save(NULL, FLASHCART_SAVE_TYPE_NONE);
        menu_show_error(menu, "Your place can't be read.\n\nThe SD card may be damaged. Start the game from the beginning to play anyway.");
        return;
    }

    if (!launch_record(menu, menu->load.emulated_path, NULL, BOOKKEEPING_TYPE_EMULATED)) {
        sector_cache_on_access(NULL);
        flashcart_load_save(NULL, FLASHCART_SAVE_TYPE_NONE);
        menu_show_error(menu, LAUNCH_RECORD_PROBLEM " Start the game again to play anyway.");
        return;
    }
    cart_load_draw_end();
    cart_load_stage_emulator_panel(menu, console->emulator, in_game_panel);
    menu->next_mode = MENU_MODE_BOOT;
    menu->boot_params->device_type = BOOT_DEVICE_TYPE_ROM;
    menu->boot_params->tv_type = BOOT_TV_TYPE_PASSTHROUGH;
    menu->boot_params->detect_cic_seed = true;
    menu->boot_params->cheat_list = NULL;
}


static void deinit (void) {
    ui_components_boxart_free(boxart);
    boxart = NULL;
}

void view_load_emulator_init (menu_t *menu) {
    options_menu.row_selected = -1;
    menu->load_pending.emulator_file = false;
    saves = has_older_saves = goes_on = false;
    place = (emulator_place_t) { 0 };
    button_selected = 0;
    problem[0] = '\0';
    can_start = false;

    char *path = path_get(menu->load.emulated_path);

    console = NULL;
    for (size_t i = 0; i < sizeof(systems) / sizeof(systems[0]) && !console; i++) {
        console = file_has_extensions(path, (const char *[]) { systems[i].extension, NULL }) ? &systems[i] : NULL;
    }
    if (!console) {
        menu_show_error(menu, "This game can't be played here.");
        return;
    }
    made_for = game_type_get_system(path);
    save_hint = console->save_hint;
    keys = one_of_two = NULL;

    remote_page_opened(path);
    game_name_from_file(file_basename(path), title, sizeof(title));
    write_played(menu, path);
    boxart_place = 1;
    step = STEP_GAME;
}

void view_load_emulator_display (menu_t *menu, surface_t *display) {
    continue_page_for_frame(menu);
    process(menu);

    draw(menu, display);

    if (menu->load_pending.emulator_file) {
        menu->load_pending.emulator_file = false;
        load(menu);
    }

    if (menu->next_mode != MENU_MODE_LOAD_EMULATOR) {
        deinit();
    }
}
