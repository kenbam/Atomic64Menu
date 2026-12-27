/**
 * @file take_save.c
 * @brief Start a game with the save of another player
 * @ingroup view
 */

#include <stdio.h>

#include <libdragon.h>

#include "../../flashcart/flashcart.h"
#include "../players.h"
#include "../save_copy.h"
#include "../save_history.h"
#include "../save_path.h"
#include "../sound.h"
#include "../ui_components/constants.h"
#include "pak_ui.h"
#include "views.h"

#define LIST_Y      (VISIBLE_AREA_Y0 + 45)

static take_save_path_t *get_path;
static const game_save_t *own_save;
static char game_title[GAME_NAME_LENGTH];
static menu_mode_t back_mode;
static int owners[PLAYERS_MAX];
static int owner_count;
static int selected;
static char message[256];
static bool done;

static bool has_save (menu_t *menu, take_save_path_t *path_of, int player) {
    path_t *path = path_of(menu, player);
    // The first start of a game makes an unused one.
    bool found = save_copy_is_there(path_get(path)) && !save_copy_is_unused(path_get(path));
    path_free(path);
    return found;
}

bool take_save_is_possible (menu_t *menu, take_save_path_t *path_of) {
    if (players_count() < 2 || has_save(menu, path_of, players_current())) {
        return false;
    }
    for (int i = 0; i < players_count(); i++) {
        if (i != players_current() && has_save(menu, path_of, i)) {
            return true;
        }
    }
    return false;
}

void take_save_open (menu_t *menu, take_save_path_t *path_of, const game_save_t *save, const char *title, menu_mode_t return_mode) {
    get_path = path_of;
    own_save = save;
    snprintf(game_title, sizeof(game_title), "%s", title);
    back_mode = return_mode;
    menu->next_mode = MENU_MODE_TAKE_SAVE;
}

static void get_row (void *arg, int index, list_row_t *row) {
    snprintf(row->text, sizeof(row->text), "%s", players_get(owners[index])->name);
}

static save_copy_err_t copy (menu_t *menu, path_t *game) {
    path_t *from = get_path(menu, owners[selected]);
    path_t *to = get_path(menu, players_current());
    bool ready = save_path_create_folder(to, game);
    if (ready && save_copy_is_unused(path_get(to))) {
        ready = save_history_keep_unused(own_save, menu->current_time);
    }
    save_copy_err_t err = ready ? save_copy(path_get(from), path_get(to)) : SAVE_COPY_ERR_WRITE;
    path_free(from);
    path_free(to);
    menu->browser.reload = true;    // There is a new file
    return err;
}

static void run (menu_t *menu) {
    const char *owner = players_get(owners[selected])->name;
    if (flashcart_save_is_open()) {
        // The flashcart can still write to the save.
        done = false;
        sound_play_effect(SFX_ERROR);
        snprintf(message, sizeof(message), "Nothing was changed.\n\nTurn the N64 off and on again.");
        return;
    }
    save_copy_err_t err = copy(menu, back_mode == MENU_MODE_LOAD_EMULATOR ? menu->load.emulated_path : menu->load.rom_path);
    done = err == SAVE_COPY_OK || err == SAVE_COPY_ERR_EXISTS;
    sound_play_effect(err == SAVE_COPY_OK ? SFX_ENTER : SFX_ERROR);
    switch (err) {
        case SAVE_COPY_OK:
            snprintf(message, sizeof(message), "Done. You go on from where %s was.\n\n%s keeps the save, and from now on each of you has their own.", owner, owner);
            break;
        case SAVE_COPY_ERR_EXISTS:
            snprintf(message, sizeof(message), "Nothing was changed.\n\nYou already have a save of this game.");
            break;
        case SAVE_COPY_ERR_EMPTY:
            snprintf(message, sizeof(message), "Nothing was changed.\n\nThe save of %s is empty.", owner);
            break;
        case SAVE_COPY_ERR_READ:
            snprintf(message, sizeof(message), "Nothing was changed.\n\nThe save of %s can't be read.", owner);
            break;
        case SAVE_COPY_ERR_WRITE:
            snprintf(message, sizeof(message), "Nothing was changed.\n\nThe save can't be written. The SD card may be full or write-protected.");
            break;
    }
}

static void process (menu_t *menu) {
    if (message[0]) {
        if (menu->actions.enter || menu->actions.back) {
            message[0] = '\0';
            sound_play_effect(SFX_ENTER);
            if (done) {
                menu->next_mode = back_mode;
            }
        }
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = back_mode;
    } else if (menu->actions.enter && selected < owner_count) {
        run(menu);
    } else {
        pak_ui_list_move(menu, owner_count, &selected);
    }
}

static void draw (surface_t *d) {
    canvas_begin(d);
    ui_components_background_draw();
    ui_components_layout_draw();
    ui_components_title_draw(game_title);
    ui_components_main_text_draw(STL_GRAY, ALIGN_CENTER, VALIGN_TOP, "\nWhose save do you want to start with?");
    ui_components_list_draw(LIST_Y, owner_count, selected, get_row, NULL);
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "%s\nB: Back", owner_count > 0 ? "A: Copy this save" : "");
    if (message[0]) {
        ui_components_messagebox_draw("%s\n\nA: OK", message);
    }
    canvas_show();
}

void view_take_save_init (menu_t *menu) {
    message[0] = '\0';
    done = false;
    selected = 0;
    owner_count = 0;
    for (int i = 0; i < players_count(); i++) {
        if (i != players_current() && has_save(menu, get_path, i)) {
            owners[owner_count++] = i;
        }
    }
}

void view_take_save_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(display);
}
