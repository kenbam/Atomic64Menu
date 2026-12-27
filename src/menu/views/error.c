#include "views.h"
#include "../browser_history.h"
#include "../look.h"
#include "../pad.h"
#include "../sound.h"
#include "utils/fs.h"
#include <stdio.h>
#include <string.h>

static char error_message_buffer[512];
static menu_mode_t return_mode;

/** Where to go after an error in this screen. The page of a game may be what failed, so that goes back to its list. */
static menu_mode_t get_return_mode (menu_t *menu) {
    switch (menu->mode) {
        case MENU_MODE_HISTORY:
        case MENU_MODE_FAVORITE:
        case MENU_MODE_PLAYTIME:
        case MENU_MODE_SETTINGS_EDITOR:
            return menu->mode;
        case MENU_MODE_DISCOVER:
        case MENU_MODE_SIMILAR:
            // Not if it failed to open, that would repeat forever.
            return view_discover_is_open() ? menu->mode : MENU_MODE_BROWSER;
        case MENU_MODE_LOAD_ROM:
        case MENU_MODE_LOAD_DISK:
        case MENU_MODE_LOAD_EMULATOR:
        case MENU_MODE_CHEATS:
            return menu->load.back_mode ? menu->load.back_mode : MENU_MODE_BROWSER;
        default:
            return MENU_MODE_BROWSER;
    }
}

static void process (menu_t *menu) {
    if (menu->actions.back || menu->actions.enter) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = return_mode;
    }
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();

    look_begin_error();
    ui_components_messagebox_draw("%s\n\nA: OK", menu->error_message ? menu->error_message : "Something went wrong.\n\nTurn the N64 off and on again.");

    canvas_show();
}

static void deinit (menu_t *menu) {
    menu->error_message = NULL;
    error_message_buffer[0] = '\0';
    menu->flashcart_err = FLASHCART_OK;
}


void view_error_init (menu_t *menu) {
    browser_history_clear();
    ui_components_cover_move_stop();
    if (menu->flashcart_err != FLASHCART_OK) {
        debugf(
            "Flashcart error [%d]: %s\n",
            menu->flashcart_err,
            flashcart_convert_error_message(menu->flashcart_err)
        );
    }
}

void view_error_display (menu_t *menu, surface_t *display) {
    process(menu);

    draw(menu, display);

    if (menu->next_mode != MENU_MODE_ERROR) {
        deinit(menu);
    }
}

void menu_show_message (menu_t *menu, const char *message) {
    return_mode = menu->next_mode != menu->mode ? menu->next_mode : get_return_mode(menu);
    menu->next_mode = MENU_MODE_ERROR;
    snprintf(error_message_buffer, sizeof(error_message_buffer), "%s", message);
    menu->error_message = error_message_buffer;
}

bool menu_show_damaged_folder (menu_t *menu) {
    const char *path = directory_take_damaged();
    if (!path) {
        return false;
    }
    bool is_root = strcmp(path, "/") == 0;
    char text[sizeof(error_message_buffer)];
    snprintf(text, sizeof(text), "The %s%s of the SD card is damaged.\n\n"
        "Some of its files may be missing in the menu. A PC can repair this: let it check the card for errors.",
        is_root ? "main folder" : "folder ", is_root ? "" : path);
    menu_show_error(menu, text);
    return true;
}

void menu_show_card_error (menu_t *menu) {
    if (!menu_show_damaged_folder(menu)) {
        menu_show_error(menu, ERROR_TEXT_CARD_READ);
    }
}

void menu_show_error (menu_t *menu, const char *error_message) {
    sound_play_effect(SFX_ERROR);
#ifdef FEATURE_PERF_TRACE
    debugf("ERROR %.60s\n", error_message ? error_message : "");
#endif
    if (menu->mode != MENU_MODE_ERROR) {
        return_mode = get_return_mode(menu);
    }
    menu->next_mode = MENU_MODE_ERROR;
    pad_forget();
    flashcart_launch_failed();      // If that is the error
    if (error_message && error_message[0] != '\0') {
        snprintf(error_message_buffer, sizeof(error_message_buffer), "%s", error_message);
        menu->error_message = error_message_buffer;
    } else {
        snprintf(error_message_buffer, sizeof(error_message_buffer), "Something went wrong.\n\nTurn the N64 off and on again.");
        menu->error_message = error_message_buffer;
    }
}
