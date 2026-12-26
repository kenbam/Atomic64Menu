/**
 * @file older_saves.c
 * @brief The copies of earlier save files of a game, and putting one back
 * @ingroup view
 */

#include <stdio.h>

#include <libdragon.h>

#include "../save_history.h"
#include "../sound.h"
#include "../ui_components/constants.h"
#include "pak_ui.h"
#include "views.h"

#define LIST_Y      (VISIBLE_AREA_Y0 + 40)

static game_save_t save;
static char game_title[GAME_NAME_LENGTH];
static menu_mode_t back_mode;

static save_history_t history;
static int selected;
static int present;             // the copy that is the same as the present save, or -1
static bool asked;
static bool running;
static const char *message;


void older_saves_open (menu_t *menu, const game_save_t *game_save, const char *title, menu_mode_t return_mode) {
    save = *game_save;
    snprintf(game_title, sizeof(game_title), "%s", title);
    back_mode = return_mode;
    menu->next_mode = MENU_MODE_OLDER_SAVES;
}

static void load_list (void) {
    save_history_list(&save, &history);
    present = save_history_find_present(&save, &history);
}

static void format_date (int index, char *out, size_t size) {
    struct tm date;
    char text[40];
    if (!save_history_get_date(&history.copies[index], &date) || strftime(text, sizeof(text), "%Y, %I:%M %p", &date) == 0) {
        snprintf(out, size, "No date");
        return;
    }
    char month[8];
    strftime(month, sizeof(month), "%b", &date);
    snprintf(out, size, "%s %d, %s", month, date.tm_mday, text);
}

static void get_row (void *arg, int index, list_row_t *row) {
    format_date(index, row->text, sizeof(row->text));
    if (index == present) {
        snprintf(row->detail, sizeof(row->detail), "In use now");
    }
}

static bool can_restore (void) {
    return selected < history.count && selected != present;
}

static void process (menu_t *menu) {
    if (message) {
        if (menu->actions.enter || menu->actions.back) {
            message = NULL;
            sound_play_effect(SFX_ENTER);
        }
    } else if (asked) {
        if (menu->actions.enter) {
            asked = false;
            running = true;
            sound_play_effect(SFX_ENTER);
        } else if (menu->actions.back) {
            asked = false;
            sound_play_effect(SFX_EXIT);
        }
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = back_mode;
    } else if (menu->actions.enter && can_restore()) {
        asked = true;
        sound_play_effect(SFX_ENTER);
    } else {
        pak_ui_list_move(menu, history.count, &selected);
    }
}

static void draw (surface_t *d) {
    canvas_begin(d);
    ui_components_background_draw();
    ui_components_layout_draw();
    ui_components_title_draw(game_title);
    ui_components_main_text_draw(STL_GRAY, ALIGN_CENTER, VALIGN_TOP, "\nYour save when the game was started");
    ui_components_list_draw(LIST_Y, history.count, selected, get_row, NULL);
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "%s\nB: Back", can_restore() ? "A: Put back" : "");
    if (asked) {
        char date[40];
        format_date(selected, date, sizeof(date));
        ui_components_messagebox_draw(
            "Put this save back?\n%s\n\n"
            "The save you have now stays in this list.\n\n"
            "A: Put back        B: Cancel",
            date
        );
    }
    if (message) {
        ui_components_messagebox_draw("%s\n\nA: Continue", message);
    }
    canvas_show();
}

static void run (menu_t *menu) {
    save_copy_t copy = history.copies[selected];
    menu->browser.reload = true;    // The save can be a new file
    save_history_err_t err = save_history_restore(&save, &copy, menu->current_time);
    if (err != SAVE_HISTORY_OK) {
        sound_play_effect(SFX_ERROR);
    }
    switch (err) {
        case SAVE_HISTORY_OK:
            message = "Done. The game goes on from this save.";
            break;
        case SAVE_HISTORY_ERR_KEEP:
            message = "Nothing was changed.\n\nThe save you have now could not be copied first. The SD card may be full.";
            break;
        case SAVE_HISTORY_ERR_DAMAGED:
            message = "Nothing was changed.\n\nThis older save is damaged.";
            break;
        case SAVE_HISTORY_ERR_WRITE:
            message = "The save could not be put back.\n\nThe SD card may be full.";
            break;
    }
    load_list();
    // The row can have moved down.
    selected = 0;
    for (int i = 0; i < history.count; i++) {
        if (history.copies[i].number == copy.number) {
            selected = i;
        }
    }
}

void view_older_saves_init (menu_t *menu) {
    message = NULL;
    asked = running = false;
    selected = 0;
    load_list();
}

void view_older_saves_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(display);
    if (running) {
        running = false;
        run(menu);
    }
}
