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
#include "../sound.h"
#include "pak_file.h"
#include "pak_ui.h"
#include "views.h"

typedef struct {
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
            backups[count++] = (backup_t) { .name = name, .is_note = notes };
        }
    }
}

static int compare_backups (const void *a, const void *b) {
    const backup_t *first = a;
    const backup_t *second = b;
    // The names start with the date, so this puts the newest first.
    return first->is_note != second->is_note ? first->is_note - second->is_note : strcasecmp(second->name, first->name);
}

/** The names are like "Pak 2026-12-25 22.01 MARIO KART 64 +1". Show what is in it, and the day. */
static void row (int index, char *left, size_t left_size, char *right, size_t right_size) {
    static const char *months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    const backup_t *backup = &backups[index];
    int year, month, day, hour, minute, length = 0;
    const char *name = backup->name;
    int found = sscanf(name, "%*s %d-%d-%d %d.%d %n", &year, &month, &day, &hour, &minute, &length);
    if (found == 5 && month >= 1 && month <= 12 && length > 0 && name[length] && name[length] != '.') {
        name += length;
        snprintf(right, right_size, "%s %d, %d:%02d %s", months[month - 1], day, ((hour + 11) % 12) + 1, minute, hour < 12 ? "AM" : "PM");
    } else {
        snprintf(right, right_size, "%s", backup->is_note ? "one save" : "whole pak");
    }
    snprintf(left, left_size, "%s", name);
    char *extension = strrchr(left, '.');
    if (extension) {
        *extension = '\0';
    }
    if (found == 5 && backup->is_note) {
        strlcat(left, ", one save", left_size);
    }
}

static void process (menu_t *menu) {
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_CONTROLLER_PAK;
    } else if (menu->actions.enter && count > 0) {
        const backup_t *backup = &backups[selected];
        path_t *path = path_create(backup->is_note ? pak_backup_notes_directory() : pak_backup_directory());
        path_push(path, backup->name);
        pak_file_open(menu, path_get(path), backup->name, MENU_MODE_PAK_BACKUPS);
        path_free(path);
        sound_play_effect(SFX_ENTER);
    } else {
        pak_ui_list_move(menu, count, &selected);
    }
}

static void draw (surface_t *d) {
    rdpq_attach(d, NULL);
    ui_components_background_draw();
    ui_components_layout_draw();
    ui_components_title_draw("Restore from the SD card");
    if (count > 0) {
        pak_ui_list_draw(count, selected, row);
    } else {
        ui_components_main_text_draw(STL_GRAY, ALIGN_CENTER, VALIGN_CENTER, "There are no backups yet.");
    }
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "%s\nB: Back", count > 0 ? "A: Open" : "");
    rdpq_detach_show();
}

void view_pak_backups_init (menu_t *menu) {
    add_backups(pak_backup_directory(), false);
    add_backups(pak_backup_notes_directory(), true);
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
