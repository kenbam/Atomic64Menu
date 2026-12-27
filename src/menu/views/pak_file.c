/**
 * @file pak_file.c
 * @brief A Controller Pak file, and putting it on a real pak
 * @ingroup view
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../pak_backup.h"
#include "../pak_file_name.h"
#include "../pad.h"
#include "../screensaver.h"
#include "../sound.h"
#include "pak_file.h"
#include "pak_ui.h"
#include "utils/fs.h"
#include "views.h"

static char file_path[512];
static char file_title[128];
static menu_mode_t back_mode;

static uint8_t *data;
static size_t size;             // of a single save
static int banks;               // of a whole pak
static pak_contents_t contents;
static pak_err_t load_error;

static bool asked;
static bool running;
static char message[512];


bool pak_file_is_pak (const char *name) {
    static const char *extensions[] = { "pak", "mpk", NULL };
    return file_has_extensions((char *)name, extensions);
}

bool pak_file_is_note (const char *name) {
    static const char *extensions[] = { "paknote", "mpkn", NULL };
    return file_has_extensions((char *)name, extensions);
}

void pak_file_open (menu_t *menu, const char *path, const char *title, menu_mode_t return_mode) {
    snprintf(file_path, sizeof(file_path), "%s", path);
    if (title) {
        snprintf(file_title, sizeof(file_title), "%s", title);
    } else {
        struct tm when;
        pak_file_name_split(file_basename(file_path), file_title, sizeof(file_title), &when);
        size_t length = strlen(file_title);
        if (when.tm_mday > 0 && length + 24 < sizeof(file_title)) {
            length += strftime(file_title + length, sizeof(file_title) - length, ", %B ", &when);
            snprintf(file_title + length, sizeof(file_title) - length, "%d", when.tm_mday);
        }
    }
    back_mode = return_mode;
    menu->next_mode = MENU_MODE_PAK_FILE;
}

static bool is_note (void) {
    return banks == 0;
}

static bool can_write (void) {
    pak_slot_state_t state = pak_ui_reader()->state;
    // A broken pak can be replaced as a whole, but nothing can be added to it.
    return state == PAK_SLOT_READY || (state == PAK_SLOT_DAMAGED && !is_note());
}

static bool replaces_same_save (void) {
    const pak_contents_t *target = &pak_ui_reader()->contents;
    for (int i = 0; i < target->count; i++) {
        if (strcmp(target->notes[i].name, contents.notes[0].name) == 0 &&
            strcmp(target->notes[i].game_code, contents.notes[0].game_code) == 0) {
            return true;
        }
    }
    return false;
}

static void process (menu_t *menu) {
    if (asked) {
        screensaver_keep_awake();
    }
    if (message[0]) {
        if (menu->actions.enter || menu->actions.back) {
            message[0] = '\0';
            sound_play_effect(SFX_ENTER);
        }
    } else if (asked) {
        if (menu->actions.enter && can_write()) {
            asked = false;
            running = true;
            sound_play_effect(SFX_ENTER);
        } else if (menu->actions.back || !can_write()) {
            asked = false;
            sound_play_effect(SFX_EXIT);
        }
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = back_mode;
    } else if (load_error == PAK_OK && (menu->actions.go_left || menu->actions.go_right)) {
        pak_ui_reader_move(menu->actions.go_right ? 1 : -1);
        sound_play_effect(SFX_CURSOR);
    } else if (load_error == PAK_OK && menu->actions.enter && can_write()) {
        // Nothing gets lost on an empty pak, so there is nothing to ask.
        const pak_reader_t *reader = pak_ui_reader();
        asked = reader->state == PAK_SLOT_DAMAGED || (is_note() ? replaces_same_save() : reader->contents.count > 0);
        running = !asked;
        sound_play_effect(SFX_ENTER);
    }
}

static void draw_question (void) {
    const pak_reader_t *reader = pak_ui_reader();
    if (is_note()) {
        ui_components_messagebox_draw(
            "The Controller Pak already has %s.\n\n"
            "Replace it? The whole Controller Pak is backed up to the SD card first.\n\n"
            "A: Replace        B: Cancel",
            contents.notes[0].name
        );
    } else {
        ui_components_messagebox_draw(
            "Replace everything on the Controller Pak in controller %d?\n\n"
            "This removes %s. The Controller Pak is backed up to the SD card first.\n\n"
            "A: Replace        B: Cancel",
            reader->port + 1,
            reader->state == PAK_SLOT_DAMAGED ? "what is left on it" : pak_ui_count_saves(reader->contents.count)
        );
    }
}

static void draw (surface_t *d) {
    const pak_reader_t *reader = pak_ui_reader();
    canvas_begin(d);
    ui_components_background_draw();
    ui_components_layout_draw();
    ui_components_title_draw(file_title);

    if (load_error != PAK_OK) {
        ui_components_main_text_draw(STL_ORANGE, ALIGN_CENTER, VALIGN_CENTER, "%s", pak_error_text(load_error));
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\nB: Back");
        canvas_show();
        return;
    }

    char status[80];
    menu_font_style_t style;
    pak_ui_reader_describe(status, sizeof(status), &style);

    pak_ui_contents_draw(&contents, -1);
    if (contents.count == 0) {
        ui_components_main_text_draw(STL_GRAY, ALIGN_CENTER, VALIGN_CENTER, "There are no saves on this pak.");
    }

    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "%s\nB: Back", can_write() ? "A: Put on the Controller Pak" : "");
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "◀ Controller %d ▶", reader->port + 1);
    ui_components_actions_bar_text_draw(style, ALIGN_RIGHT, VALIGN_TOP, "\n%s", status);

    if (asked) {
        draw_question();
    }
    if (message[0]) {
        ui_components_messagebox_draw("%s\n\nA: OK", message);
    }
    canvas_show();
}

static void run (menu_t *menu) {
    const pak_reader_t *reader = pak_ui_reader();
    char path[PAK_BACKUP_PATH_LENGTH];
    pak_change_t change = {
        .type = is_note() ? PAK_CHANGE_ADD_NOTE : PAK_CHANGE_REPLACE,
        .data = data,
        .size = size,
        .banks = banks,
        .header = reader->header,
        .reason = "before restore",
    };
    menu->browser.reload = true;    // The backup is a new file
    pak_err_t err = pak_change_apply(reader->port, &change, menu->current_time, path, pak_ui_progress);
    if (err != PAK_OK) {
        sound_play_effect(SFX_ERROR);
    }
    snprintf(message, sizeof(message), "%s%s%s",
        err == PAK_OK ? "Done. It is on the Controller Pak now." : pak_error_text(err),
        path[0] ? "\n\nWhat was on it before is in\n" : "", path[0] ? pak_ui_short_path(path) : "");
    pak_ui_reader_start(reader->port);
}

void view_pak_file_init (menu_t *menu) {
    message[0] = '\0';
    asked = running = false;
    data = NULL;
    size = 0;
    banks = 0;
    memset(&contents, 0, sizeof(contents));
    if (pak_file_is_note(file_path)) {
        load_error = pak_note_file_load(file_path, &data, &size);
        if (load_error == PAK_OK) {
            contents.count = 1;
            contents.notes[0].pages = (size - PAK_NOTE_HEADER_SIZE + PAK_PAGE_SIZE - 1) / PAK_PAGE_SIZE;
            pak_note_header_describe(data, &contents.notes[0]);
        }
    } else {
        load_error = pak_file_load(file_path, &data, &banks);
        if (load_error == PAK_OK) {
            pak_image_list(data, &contents);
        }
    }
    pak_ui_reader_start(pak_ui_reader()->port);
}

void view_pak_file_deinit (menu_t *menu) {
    free(data);
    data = NULL;
    pak_ui_reader_end();
}

void view_pak_file_display (menu_t *menu, surface_t *display) {
    if (load_error == PAK_OK) {
        pak_ui_reader_poll();
    }
    process(menu);
    draw(display);
    if (running) {
        run(menu);
        pad_forget();
        running = false;
    }
}
