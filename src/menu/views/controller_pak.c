/**
 * @file controller_pak.c
 * @brief The saves on a real Controller Pak
 * @ingroup view
 */

#include <stdio.h>
#include <string.h>

#include "../pak_backup.h"
#include "../pad.h"
#include "../screensaver.h"
#include "../sound.h"
#include "pak_ui.h"
#include "views.h"

typedef enum {
    TASK_NONE,
    TASK_BACKUP,
    TASK_COPY,
    TASK_DELETE,
    TASK_ERASE,
} task_t;

static int selected;
static task_t asked;            // waits for an answer
static task_t running;          // starts after this frame
static char message[512];


static const pak_note_t *get_selected_save (void) {
    const pak_contents_t *contents = &pak_ui_reader()->contents;
    return contents->count > 0 ? &contents->notes[selected] : NULL;
}

static bool can_change (void) {
    pak_slot_state_t state = pak_ui_reader()->state;
    return state == PAK_SLOT_READY || state == PAK_SLOT_DAMAGED;
}

static void open_backups (menu_t *menu, void *arg) {
    menu->next_mode = MENU_MODE_PAK_BACKUPS;
}

static void ask_task (menu_t *menu, void *arg) {
    task_t task = (task_t)(intptr_t)arg;
    if (!can_change()) {
        snprintf(message, sizeof(message), "There is no Controller Pak to change in this controller.");
    } else if (task != TASK_ERASE && !get_selected_save()) {
        snprintf(message, sizeof(message), "There are no saves on this Controller Pak.");
    } else if (task == TASK_COPY) {
        running = task;
    } else {
        asked = task;
    }
}

static component_context_menu_t options_menu = { .list = {
    { .text = "Restore from the SD card", .action = open_backups },
    { .text = "Copy this save to the SD card", .action = ask_task, .arg = (void *)(intptr_t)TASK_COPY },
    { .text = "Delete this save", .action = ask_task, .arg = (void *)(intptr_t)TASK_DELETE },
    { .text = "Erase the Controller Pak", .action = ask_task, .arg = (void *)(intptr_t)TASK_ERASE },
    COMPONENT_CONTEXT_MENU_LIST_END,
}};

static void process (menu_t *menu) {
    const pak_reader_t *reader = pak_ui_reader();

    if (message[0]) {
        if (menu->actions.enter || menu->actions.back) {
            message[0] = '\0';
            sound_play_effect(SFX_ENTER);
        }
        return;
    }
    if (asked) {
        if (menu->actions.enter && can_change()) {
            running = asked;
            asked = TASK_NONE;
            sound_play_effect(SFX_ENTER);
        } else if (menu->actions.back || !can_change()) {
            // The question was about a pak that may be gone.
            asked = TASK_NONE;
            sound_play_effect(SFX_EXIT);
        }
        return;
    }
    if (ui_components_context_menu_process(menu, &options_menu)) {
        return;
    }

    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = menu->tab;
    } else if (menu->actions.go_left || menu->actions.go_right) {
        pak_ui_reader_move(menu->actions.go_right ? 1 : -1);
        selected = 0;
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.enter && reader->state == PAK_SLOT_READY) {
        running = TASK_BACKUP;
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.enter && reader->state == PAK_SLOT_DAMAGED) {
        asked = TASK_ERASE;
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.enter && reader->state == PAK_SLOT_VIRTUAL) {
        menu->next_mode = MENU_MODE_VIRTUAL_PAKS;
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.options && !can_change()) {
        open_backups(menu, NULL);
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.options) {
        ui_components_context_menu_show(&options_menu);
        sound_play_effect(SFX_SETTING);
    } else {
        pak_ui_list_move(menu, reader->contents.count, &selected);
    }
}

static void draw_question (void) {
    const pak_reader_t *reader = pak_ui_reader();
    if (asked == TASK_DELETE) {
        ui_components_messagebox_draw(
            "Delete %s?\n\n"
            "The whole Controller Pak is backed up to the SD card first.\n\n"
            "A: Delete        B: Cancel",
            get_selected_save()->name
        );
    } else if (asked == TASK_ERASE && reader->state == PAK_SLOT_DAMAGED) {
        ui_components_messagebox_draw(
            "Games can't use this Controller Pak. Erase it to use it again.\n\n"
            "What is left on it is copied to the SD card first.\n\n"
            "A: Erase        B: Cancel"
        );
    } else if (asked == TASK_ERASE) {
        ui_components_messagebox_draw(
            "Erase the pak in controller %d?\n\n"
            "This deletes %s. The Controller Pak is backed up to the SD card first.\n\n"
            "A: Erase        B: Cancel",
            reader->port + 1, pak_ui_count_saves(reader->contents.count)
        );
    }
}

/** Says what to do when there is no list of saves, NULL if there is one. */
static const char *get_advice (const pak_reader_t *reader) {
    switch (reader->state) {
        case PAK_SLOT_READING: return NULL;
        case PAK_SLOT_NO_CONTROLLER: return "Connect a controller here,\nor choose another one with ◀ ▶.";
        case PAK_SLOT_EMPTY:
        case PAK_SLOT_RUMBLE_PAK:
        case PAK_SLOT_OTHER: return "Put a Controller Pak into this controller.";
        case PAK_SLOT_UNREADABLE: return "Take the Controller Pak out and put it back in.";
        case PAK_SLOT_DAMAGED: return "Games can't use this Controller Pak until it is erased.";
        case PAK_SLOT_VIRTUAL: return "The saves on it belong to a virtual pak.\nYour own saves are safe on the SD card.";
        case PAK_SLOT_READY: return reader->contents.count == 0 ? "This Controller Pak is empty." : NULL;
    }
    return NULL;
}

static void draw (surface_t *d) {
    const pak_reader_t *reader = pak_ui_reader();
    char status[80];
    menu_font_style_t style;
    pak_ui_reader_describe(status, sizeof(status), &style);

    canvas_begin(d);
    ui_components_background_draw();
    ui_components_layout_draw();

    ui_components_title_draw("Controller Pak");
    ui_components_main_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\n◀ Controller %d ▶\n", reader->port + 1);
    ui_components_main_text_draw(style, ALIGN_RIGHT, VALIGN_TOP, "\n%s\n", status);
    pak_ui_contents_draw(&reader->contents, selected);
    const char *advice = get_advice(reader);
    if (advice) {
        ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_CENTER, "%s", advice);
    }

    const char *action = "";
    if (reader->state == PAK_SLOT_READY) {
        action = "A: Back up to the SD card";
    } else if (reader->state == PAK_SLOT_DAMAGED) {
        action = "A: Erase to use it again";
    } else if (reader->state == PAK_SLOT_VIRTUAL) {
        action = "A: Put your own saves back";
    }
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "%s\nB: Back", action);
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, can_change() ? "\nR: Options" : "\nR: Backups on the SD card");

    ui_components_context_menu_draw(&options_menu);
    draw_question();
    if (message[0]) {
        ui_components_messagebox_draw("%s\n\nA: OK", message);
    }
    canvas_show();
}

static void run (menu_t *menu, task_t task) {
    const pak_reader_t *reader = pak_ui_reader();
    int port = reader->port;
    char path[PAK_BACKUP_PATH_LENGTH];
    pak_err_t err;
    const char *done;
    menu->browser.reload = true;    // Backups are new files

    if (task == TASK_BACKUP) {
        err = pak_backup_create(port, menu->current_time, path, pak_ui_progress);
        done = "Backed up to the SD card.";
    } else if (task == TASK_COPY) {
        err = pak_backup_note(port, reader->header, get_selected_save()->index, menu->current_time, path, pak_ui_progress);
        done = "Copied to the SD card.";
    } else {
        pak_change_t change = {
            .type = task == TASK_ERASE ? PAK_CHANGE_ERASE : PAK_CHANGE_DELETE_NOTE,
            .index = task == TASK_DELETE ? get_selected_save()->index : 0,
            .header = reader->header,
            .reason = task == TASK_ERASE ? "before erase" : "before delete",
        };
        err = pak_change_apply(port, &change, menu->current_time, path, pak_ui_progress);
        done = task == TASK_ERASE ? "Erased.\n\nA backup is on the SD card." : "Deleted.\n\nA backup is on the SD card.";
    }

    if (err == PAK_OK) {
        snprintf(message, sizeof(message), "%s", path[0] ? done : "Done.");
    } else {
        sound_play_effect(SFX_ERROR);
        // After a failed write there is a backup.
        snprintf(message, sizeof(message), "%s%s%s", pak_error_text(err),
            path[0] ? "\n\nThe backup is\n" : "", path[0] ? pak_ui_short_path(path) : "");
    }
    if (err != PAK_OK || task == TASK_DELETE || task == TASK_ERASE) {
        pak_ui_reader_start(port);
        selected = 0;
    }
}

void view_controller_pak_init (menu_t *menu) {
    message[0] = '\0';
    asked = running = TASK_NONE;
    selected = 0;
    pak_ui_reader_start(pak_ui_reader()->port);
    ui_components_context_menu_init(&options_menu);
}

void view_controller_pak_deinit (menu_t *menu) {
    pak_ui_reader_end();
}

void view_controller_pak_display (menu_t *menu, surface_t *display) {
    pak_ui_reader_poll();
    if (selected >= pak_ui_reader()->contents.count) {
        selected = 0;
    }
    if (asked || pak_ui_reader()->state == PAK_SLOT_READING) {
        screensaver_keep_awake();
    }
    process(menu);
    draw(display);
    if (running) {
        run(menu, running);
        pad_forget();
        running = TASK_NONE;
    }
}
