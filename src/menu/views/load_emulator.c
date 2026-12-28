#include "../cart_load.h"
#include "../favorites.h"
#include "../game_name.h"
#include "../launch_record.h"
#include "boot/boot.h"
#include "flashcart/sector_cache.h"
#include "utils/fs.h"
#include "../player_start.h"
#include "../players.h"
#include "../remote.h"
#include "../sound.h"
#include "../time_text.h"
#include "../virtual_pak.h"
#include "pak_ui.h"
#include "views.h"


static const char *emu_nes_rom_extensions[] = { "nes", NULL };
static const char *emu_snes_rom_extensions[] = { "sfc", "smc", NULL };
static const char *emu_gameboy_rom_extensions[] = { "gb", NULL };
static const char *emu_gameboy_color_rom_extensions[] = { "gbc", NULL };
static const char *emu_sega_8bit_rom_extensions[] = { "sms", "gg", "sg", NULL };
static const char *emu_fairchild_channelf_rom_extensions[] = { "chf", NULL };

#define LOAD_SLICE_MS   (8)     // Per frame

/** What the page reads from the card, in this order. */
typedef enum {
    STEP_GAME,
    STEP_PROBLEM,
    STEP_SAVE_HINT,
    STEP_BOXART,
    STEP_SAVES,
    STEP_OLDER_SAVES,
    STEP_DONE,
} step_t;

static step_t step = STEP_DONE;
static int boxart_place;                // One of BOXART_PLACES
static cart_load_emu_type_t emu_type;
static emulated_game_t game;
static char title[GAME_NAME_LENGTH];
static game_save_t game_save;
static bool saves;               // The emulator
static bool has_older_saves;
static const char *save_hint;
static char played[96];
static char problem[160];               // What is missing, or empty
static bool can_start;
static component_boxart_t *boxart;

static char *format_emulator_name (cart_load_emu_type_t emulator_info) {
    switch (emulator_info) {
        case CART_LOAD_EMU_TYPE_NES:
            return "NES";
        case CART_LOAD_EMU_TYPE_SNES:
            return "Super Nintendo";
        case CART_LOAD_EMU_TYPE_GAMEBOY:
            return "Game Boy";
        case CART_LOAD_EMU_TYPE_GAMEBOY_COLOR:
            return "Game Boy Color";
        case CART_LOAD_EMU_TYPE_SEGA_GENERIC_8BIT:
            return "Sega Master System or Game Gear";
        case CART_LOAD_EMU_TYPE_FAIRCHILD_CHANNELF:
            return "Fairchild Channel F";
        default:
            return "Unknown";
    }
}


static void write_played (menu_t *menu, const char *path) {
    const playtime_entry_t *entry = playtime_get_if_cached(&menu->playtime, path);
    time_text_last_played(entry ? entry->last_played : 0, menu->current_time, played, sizeof(played));
    if (entry && entry->total_seconds > 0) {
        char total[24];
        time_text_duration(entry->total_seconds, total, sizeof(total));
        snprintf(played + strlen(played), sizeof(played) - strlen(played), "\n%s total", total);
    }
}

/** Returns true if it needs another step of the same kind. */
static bool run_step (menu_t *menu) {
    char *path = path_get(menu->load.emulated_path);
    switch (step) {
        case STEP_GAME:
            if (!cart_load_read_emulated_game(menu, &game) && file_is_missing(path)) {
                menu_show_error(menu, ERROR_TEXT_GAME_MISSING);
                step = STEP_DONE;
            }
            break;
        case STEP_PROBLEM:
            can_start = !cart_load_emulator_find_problem(menu, emu_type, problem, sizeof(problem));
            break;
        case STEP_SAVE_HINT:
            if (emu_type == CART_LOAD_EMU_TYPE_NES && game.has_nes_battery) {
                save_hint = cart_load_neon64_has_autosave(menu)
                    ? "\n\nAfter you save, wait 10 seconds before\nyou press reset or switch off."
                    : "\n\nTo keep your save, hold L and R in the\ngame, choose Save, and wait 5 seconds\nbefore you press reset or switch off.";
            }
            break;
        case STEP_BOXART:
            // Each place is another search of a folder
            boxart = ui_components_boxart_init_file(menu->storage_prefix, path, boxart_place);
            boxart_place <<= 1;
            return !boxart && (boxart_place & BOXART_PLACES);
        case STEP_SAVES:
            saves = cart_load_get_emulator_save(menu, emu_type, &game, &game_save);
            break;
        case STEP_OLDER_SAVES: {
            save_history_t history;
            has_older_saves = saves && save_history_list(&game_save, &history);
            break;
        }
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

static component_context_menu_t options_menu = { .row_selected = -1, .list = {
    { .action = toggle_favorite },
    [3] = COMPONENT_CONTEXT_MENU_LIST_END,
}};

static void open_options (menu_t *menu) {
    options_menu.list[0].text = favorites_has(menu, path_get(menu->load.emulated_path)) ? "Remove from favorites" : "Add to favorites";
    int row = 1;
    if (has_older_saves) {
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

static void process (menu_t *menu) {
    if (ui_components_context_menu_process(menu, &options_menu)) {
        return;
    }

    if ((menu->actions.enter || menu->actions.options) && !finish_page(menu)) {
        return;
    }

    if (menu->actions.enter && !can_start) {
        sound_play_effect(SFX_ERROR);
    } else if (menu->actions.enter) {
        sound_play_effect(SFX_ENTER);
        menu->load_pending.emulator_file = true;
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = menu->load.back_mode;
    } else if (menu->actions.options) {
        open_options(menu);
    }
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();

    const char *player = players_shown_name();
    if (menu->load_pending.emulator_file) {
        ui_components_launch_draw(0.0f, title, boxart ? boxart->image : NULL);
    } else {
        ui_components_layout_draw();

        ui_components_title_draw(title);

        ui_components_main_text_draw(
            STL_DEFAULT,
            ALIGN_LEFT, VALIGN_TOP,
            "\n"
            "\n"
            "%s game\n\n^%02X%s%s^%02X%s%s%s%s%s^%02X%s",
            format_emulator_name(emu_type), can_start ? STL_YELLOW : STL_RED, problem, problem[0] ? "\n\n" : "", STL_DEFAULT,
            player ? "Playing as " : "", player ? player : "", player ? "\n\n" : "", played,
            favorites_has(menu, path_get(menu->load.emulated_path)) ? "\n\nOne of your favorites" : "",
            STL_DEFAULT, problem[0] ? "" : save_hint
        );
        if (boxart) {
            ui_components_boxart_draw(boxart);
        }

        ui_components_actions_bar_text_draw(
            STL_DEFAULT,
            ALIGN_LEFT, VALIGN_TOP,
            "^%02XA: Play\n"
            "^%02XB: Back",
            can_start || step <= STEP_PROBLEM ? STL_DEFAULT : STL_GRAY, STL_DEFAULT
        );
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "\nR: Options");
        ui_components_context_menu_draw(&options_menu);
    }

    canvas_show();
}

static void draw_progress (float progress) {
    surface_t *d = (progress >= 1.0f) ? display_get() : display_try_get();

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
    cart_load_err_t err = cart_load_emulator(menu, emu_type, draw_progress);

    if (err == CART_LOAD_ERR_EMU_NOT_FOUND) {
        char text[128];
        snprintf(text, sizeof(text), "The emulator for this game is missing.\n\nCopy %s to /menu/emulators.", cart_load_get_emulator_file(emu_type));
        menu_show_error(menu, text);
        return;
    }
    if (err != CART_LOAD_OK) {
        menu_show_error(menu, cart_load_convert_error_message(err));
        return;
    }

    if (!launch_record(menu, menu->load.emulated_path, NULL, BOOKKEEPING_TYPE_EMULATED)) {
        sector_cache_on_access(NULL);
        flashcart_load_save(NULL, FLASHCART_SAVE_TYPE_NONE);
        menu_show_error(menu, LAUNCH_RECORD_PROBLEM " Start the game again to play anyway.");
        return;
    }
    cart_load_draw_end();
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
    saves = has_older_saves = false;
    save_hint = "";
    problem[0] = '\0';
    can_start = false;

    char *path = path_get(menu->load.emulated_path);

    if (file_has_extensions(path, emu_nes_rom_extensions)) {
        emu_type = CART_LOAD_EMU_TYPE_NES;
    } else if (file_has_extensions(path, emu_snes_rom_extensions)) {
        emu_type = CART_LOAD_EMU_TYPE_SNES;
    } else if (file_has_extensions(path, emu_gameboy_rom_extensions)) {
        emu_type = CART_LOAD_EMU_TYPE_GAMEBOY;
    } else if (file_has_extensions(path, emu_gameboy_color_rom_extensions)) {
        emu_type = CART_LOAD_EMU_TYPE_GAMEBOY_COLOR;
    } else if (file_has_extensions(path, emu_sega_8bit_rom_extensions)) {
        emu_type = CART_LOAD_EMU_TYPE_SEGA_GENERIC_8BIT;
    } else if (file_has_extensions(path, emu_fairchild_channelf_rom_extensions)) {
        emu_type = CART_LOAD_EMU_TYPE_FAIRCHILD_CHANNELF;
    } else {
        menu_show_error(menu, "This game can't be played here.");
        return;
    }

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
