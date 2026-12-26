#include "views.h"
#include "../browser_history.h"
#include "../sound.h"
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
        case MENU_MODE_LOAD_ROM:
        case MENU_MODE_LOAD_DISK:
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
    rdpq_attach(d, NULL);

    ui_components_background_draw();

    if (menu->error_message) {
        ui_components_messagebox_draw("%s", menu->error_message);
    } else {
        ui_components_messagebox_draw("Unspecified error");
    }

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "A: OK\n\n"
    );

    rdpq_detach_show();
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

void menu_show_error (menu_t *menu, char *error_message) {
    sound_play_effect(SFX_ERROR);
    if (menu->mode != MENU_MODE_ERROR) {
        return_mode = get_return_mode(menu);
    }
    menu->next_mode = MENU_MODE_ERROR;
    if (error_message && error_message[0] != '\0') {
        snprintf(error_message_buffer, sizeof(error_message_buffer), "%s", error_message);
        menu->error_message = error_message_buffer;
    } else {
        snprintf(error_message_buffer, sizeof(error_message_buffer), "%s", "Unspecified error");
        menu->error_message = error_message_buffer;
    }
}
