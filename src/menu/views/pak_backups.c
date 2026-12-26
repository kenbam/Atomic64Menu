/**
 * @file pak_backups.c
 * @brief The Controller Pak backups on the SD card
 * @ingroup view
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "../pak_backup.h"
#include "../pak_file_name.h"
#include "../sound.h"
#include "../time_text.h"
#include "pak_file.h"
#include "pak_ui.h"
#include "views.h"

typedef struct {
    const char *folder;
    char *name;
    bool is_note;
} backup_t;

static backup_t *backups;
static int count;
static int capacity;
static int selected;


static void add_backups (const char *directory, bool notes) {
    dir_t info;
    // Read to the end, or the directory stays open.
    for (int result = dir_findfirst(directory, &info); result == 0; result = dir_findnext(directory, &info)) {
        if (info.d_type == DT_DIR || !(notes ? pak_file_is_note(info.d_name) : pak_file_is_pak(info.d_name))) {
            continue;
        }
        if (count == capacity) {
            int larger = capacity ? capacity * 2 : 32;
            backup_t *list = realloc(backups, larger * sizeof(backup_t));
            if (!list) {
                continue;
            }
            backups = list;
            capacity = larger;
        }
        char *name = strdup(info.d_name);
        if (name) {
            backups[count++] = (backup_t) { .folder = directory, .name = name, .is_note = notes };
        }
    }
}

static int compare_backups (const void *a, const void *b) {
    const backup_t *first = a;
    const backup_t *second = b;
    // The names start with the date, so this puts the newest first.
    int order = first->is_note != second->is_note ? first->is_note - second->is_note : strcasecmp(second->name, first->name);
    return order ? order : strcmp(second->folder, first->folder);
}

static size_t title_length (const char *name) {
    const char *extension = strrchr(name, '.');
    return extension ? (size_t)(extension - name) : strlen(name);
}

/** What tells two backups apart that look the same in the list: the folder, or the ending. NULL if there is no other. */
static const char *get_difference (int index) {
    const backup_t *backup = &backups[index];
    size_t length = title_length(backup->name);
    for (int i = index - 1; i <= index + 1; i += 2) {
        if (i < 0 || i >= count || backups[i].is_note != backup->is_note) {
            continue;
        }
        const char *other = backups[i].name;
        if (strcasecmp(other, backup->name) == 0) {
            return strstr(backup->folder, "cpak_saves") ? "in cpak_saves" : "in pak_backups";
        }
        if (title_length(other) == length && strncasecmp(other, backup->name, length) == 0) {
            return backup->name + length;
        }
    }
    return NULL;
}

/** What is in it, and the day. */
static void row (int index, char *left, size_t left_size, char *right, size_t right_size) {
    const backup_t *backup = &backups[index];
    struct tm when;
    pak_file_name_split(backup->name, left, left_size, &when);
    if (when.tm_mday > 0) {
        time_text_date(&when, false, right, right_size);
        strlcat(left, backup->is_note ? ", one save" : "", left_size);
    } else {
        snprintf(right, right_size, "%s", backup->is_note ? "one save" : "whole pak");
    }
    const char *difference = get_difference(index);
    if (difference) {
        strlcat(left, ", ", left_size);
        strlcat(left, difference, left_size);
    }
}

static void process (menu_t *menu) {
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_CONTROLLER_PAK;
    } else if (menu->actions.enter && count > 0) {
        const backup_t *backup = &backups[selected];
        path_t *path = path_create(backup->folder);
        path_push(path, backup->name);
        pak_file_open(menu, path_get(path), NULL, MENU_MODE_PAK_BACKUPS);
        path_free(path);
        sound_play_effect(SFX_ENTER);
    } else {
        pak_ui_list_move(menu, count, &selected);
    }
}

static void draw (surface_t *d) {
    canvas_begin(d);
    ui_components_background_draw();
    ui_components_layout_draw();
    ui_components_title_draw("Restore from the SD card");
    if (count > 0) {
        pak_ui_list_draw(count, selected, row);
    } else {
        ui_components_main_text_draw(STL_GRAY, ALIGN_CENTER, VALIGN_CENTER, "There are no backups yet.");
    }
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "%s\nB: Back", count > 0 ? "A: Open" : "");
    canvas_show();
}

void view_pak_backups_init (menu_t *menu) {
    bool of_notes;
    const char *folder;
    for (int i = 0; (folder = pak_backup_get_folder(i, &of_notes)) != NULL; i++) {
        add_backups(folder, of_notes);
    }
    if (count > 0) {
        qsort(backups, count, sizeof(backup_t), compare_backups);
    }
    if (selected >= count) {
        selected = 0;
    }
}

void view_pak_backups_deinit (menu_t *menu) {
    for (int i = 0; i < count; i++) {
        free(backups[i].name);
    }
    free(backups);
    backups = NULL;
    count = capacity = 0;
}

void view_pak_backups_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(display);
}
