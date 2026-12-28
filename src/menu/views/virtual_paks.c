/**
 * @file virtual_paks.c
 * @brief The virtual paks on the SD card, and the way back from one after a game
 * @ingroup view
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "../discover_shelves.h"
#include "../game_name.h"
#include "../library_index.h"
#include "../pad.h"
#include "../playtime.h"
#include "../screensaver.h"
#include "../sound.h"
#include "../players.h"
#include "../virtual_pak.h"
#include "pak_file.h"
#include "pak_ui.h"
#include "utils/fs.h"
#include "views.h"

static const playtime_db_t *playtime;
static virtual_pak_entry_t *entries;
static int count;
static int selected;
static bool ask_delete;
static char message[512];

// The way back after a game
static bool pending;
static virtual_pak_entry_t pending_entry;
static bool try_now;
static int tried_paks;          // controllers with a pak at the last try, one bit each
static pak_err_t last_error;
static bool ask_give_up;


static int find_paks (void) {
    int paks = 0;
    for (int port = 0; port < JOYPAD_PORT_COUNT; port++) {
        paks |= pak_io_is_present(port) << port;
    }
    return paks;
}

/** The game may be gone from the card, but the library and the playtime still know it. */
static bool find_title (const char *game_id, char *title, size_t size) {
    int game = discover_find_game("", game_id);
    if (game >= 0) {
        snprintf(title, size, "%s", library_index_text(library_index_get(game)->title));
        return true;
    }
    for (uint32_t i = 0; i < playtime->count; i++) {
        const playtime_entry_t *entry = &playtime->entries[i];
        if (entry->path && strcmp(entry->game_id, game_id) == 0) {
            game_name_from_file(file_basename(entry->path), title, size);
            return true;
        }
    }
    return false;
}

static void load_list (void) {
    free(entries);
    count = virtual_pak_list(&entries, find_title, pak_ui_progress);
    if (count < 0) {
        count = 0;
    }
    if (selected >= count) {
        selected = count > 0 ? count - 1 : 0;
    }
}

static void row (int index, char *left, size_t left_size, char *right, size_t right_size) {
    snprintf(left, left_size, "%s", entries[index].title);
    snprintf(right, right_size, "Pak %u", (unsigned)entries[index].number);
}

static void give_up (menu_t *menu) {
    char path[256];
    last_error = virtual_pak_give_up(menu->current_time, path, sizeof(path));
    ask_give_up = false;
    if (last_error != PAK_OK) {
        sound_play_effect(SFX_ERROR);
        return;
    }
    pending = false;
    load_list();
    if (path[0]) {
        snprintf(message, sizeof(message), "The saves you had on it are in\n\n%s", pak_ui_short_path(path));
    }
    sound_play_effect(SFX_ENTER);
}

static void process_pending (menu_t *menu) {
    if (ask_give_up) {
        if (menu->actions.enter) {
            give_up(menu);
            pad_forget();
        } else if (menu->actions.back) {
            ask_give_up = false;
            sound_play_effect(SFX_EXIT);
        }
        return;
    }

    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = menu->tab;
    } else if (menu->actions.options) {
        ask_give_up = true;
        sound_play_effect(SFX_SETTING);
    } else {
        // Try by itself when a pak goes in, but not again and again with the same one.
        int paks = find_paks();
        if (menu->actions.enter) {
            virtual_pak_look_again();
        }
        try_now = menu->actions.enter || (paks & ~tried_paks) != 0;
        tried_paks &= paks;
    }
}

static void process_list (menu_t *menu) {
    if (message[0]) {
        if (menu->actions.enter || menu->actions.back) {
            message[0] = '\0';
            sound_play_effect(SFX_ENTER);
        }
    } else if (ask_delete) {
        if (menu->actions.enter) {
            if (!virtual_pak_delete(&entries[selected])) {
                snprintf(message, sizeof(message), "It can't be deleted. The SD card may be write-protected.");
            }
            ask_delete = false;
            menu->browser.reload = true;
            load_list();
            sound_play_effect(message[0] ? SFX_ERROR : SFX_ENTER);
        } else if (menu->actions.back) {
            ask_delete = false;
            sound_play_effect(SFX_EXIT);
        }
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = menu->tab;
    } else if (menu->actions.enter && count > 0) {
        char path[512];
        char title[128];
        virtual_pak_get_path(&entries[selected], path, sizeof(path));
        snprintf(title, sizeof(title), "%s, virtual pak %u", entries[selected].title, (unsigned)entries[selected].number);
        pak_file_open(menu, path, title, MENU_MODE_VIRTUAL_PAKS);
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.options && count > 0) {
        ask_delete = true;
        sound_play_effect(SFX_SETTING);
    } else {
        pak_ui_list_move(menu, count, &selected);
    }
}

static void draw_pending (void) {
    const char *problem = "";
    if (last_error == PAK_ERR_MISSING) {
        problem = "Put in the Controller Pak you used for the game.";
    } else if (last_error != PAK_OK) {
        problem = pak_error_text(last_error);
    }

    ui_components_title_draw("Virtual pak");
    ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER,
        "Your progress in %s\nis still on your Controller Pak.\n\n"
        "The menu saves it to the SD card and then puts your own saves back.\n\n"
        "^%02X%s",
        pending_entry.title, STL_ORANGE, problem
    );
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "A: Try again\nB: Later");
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "\nR: I lost this Controller Pak");
    if (ask_give_up) {
        ui_components_messagebox_draw(
            "Stop waiting for this Controller Pak?\n\n"
            "Progress from the last game will be lost. The saves you had on it before become a backup on the SD card.\n\n"
            "A: Stop waiting        B: Cancel"
        );
    }
}

static void draw_list (void) {
    char title[PLAYER_NAME_LENGTH + 24];
    snprintf(title, sizeof(title), "Virtual paks%s%s", players_shown_name() ? " of " : "", players_shown_name() ? players_shown_name() : "");
    ui_components_title_draw(title);
    if (count > 0) {
        pak_ui_list_draw(count, selected, row);
    } else {
        ui_components_main_text_draw(STL_GRAY, ALIGN_CENTER, VALIGN_CENTER,
            "There are no virtual paks yet.\n\n"
            "To use one, open a game, press R and choose Controller Pak."
        );
    }
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "%s\nB: Back", count > 0 ? "A: Open" : "");
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "\n%s", count > 0 ? "R: Delete" : "");
    if (ask_delete) {
        ui_components_messagebox_draw(
            "Delete virtual pak %u of %s?\n\n"
            "All saves in it will be lost.\n\n"
            "A: Delete        B: Cancel",
            (unsigned)entries[selected].number, entries[selected].title
        );
    }
    if (message[0]) {
        ui_components_messagebox_draw("%s\n\nA: OK", message);
    }
}

void view_virtual_paks_init (menu_t *menu) {
    playtime = &menu->playtime;
    message[0] = '\0';
    ask_delete = ask_give_up = try_now = false;
    tried_paks = 0;
    last_error = PAK_OK;
    pending = virtual_pak_is_pending(&pending_entry);
    if (pending) {
        pak_io_wait_for_pak();
        last_error = find_paks() ? PAK_OK : PAK_ERR_MISSING;
    } else {
        load_list();
    }
}

void view_virtual_paks_deinit (menu_t *menu) {
    free(entries);
    entries = NULL;
    count = 0;
}

void view_virtual_paks_display (menu_t *menu, surface_t *display) {
    if (ask_delete || ask_give_up) {
        screensaver_keep_awake();
    }
    if (pending) {
        process_pending(menu);
    } else {
        process_list(menu);
    }

    canvas_begin(display);
    ui_components_background_draw();
    ui_components_layout_draw();
    if (pending) {
        draw_pending();
    } else {
        draw_list();
    }
    canvas_show();

    if (pending && try_now) {
        try_now = false;
        tried_paks = find_paks();
        last_error = virtual_pak_finish(menu->current_time, pak_ui_progress);
        pad_forget();
        if (last_error == PAK_OK) {
            sound_play_effect(SFX_ENTER);
            menu->next_mode = menu->tab;
        } else {
            sound_play_effect(SFX_ERROR);
        }
    }
}
