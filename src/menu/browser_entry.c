/**
 * @file browser_entry.c
 * @brief How the files of the browser look in a list
 * @ingroup menu
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "browser_entry.h"
#include "game_name.h"
#include "library_index.h"
#include "path.h"
#include "playtime.h"
#include "time_text.h"

bool browser_entry_is_game (const entry_t *entry) {
    return entry->type == ENTRY_TYPE_ROM || entry->type == ENTRY_TYPE_DISK || entry->type == ENTRY_TYPE_EMULATOR;
}

/** Only for the files that are shown, a folder can have hundreds. */
static void look_up (menu_t *menu, entry_t *entry) {
    // The library can get this game later.
    if (entry->looked_up && (entry->game >= 0 || entry->library == library_index_count())) {
        return;
    }
    entry->looked_up = !library_index_is_loading();
    entry->library = library_index_count();
    path_t *path = entry->path ? path_create(entry->path) : path_clone_push(menu->browser.directory, entry->name);
    entry->game = library_index_find(path_get(path), 0);
    playtime_entry_t *playtime = playtime_get_if_cached(&menu->playtime, path_get(path));
    entry->last_played = playtime ? playtime->last_played : 0;
    path_free(path);
}

void browser_entry_get_title (menu_t *menu, entry_t *entry, char *out, size_t size) {
    if (!browser_entry_is_game(entry)) {
        snprintf(out, size, "%s", entry->name);
        return;
    }
    look_up(menu, entry);
    if (entry->game >= 0) {
        snprintf(out, size, "%s", library_index_text(library_index_get(entry->game)->title));
    } else {
        game_name_from_file(entry->name, out, size);
    }
}

bool browser_entry_is_in_library (menu_t *menu, entry_t *entry) {
    look_up(menu, entry);
    return entry->game >= 0;
}

static menu_font_style_t get_style (entry_type_t type) {
    switch (type) {
        case ENTRY_TYPE_DIR: return STL_YELLOW;
        case ENTRY_TYPE_ROM:
        case ENTRY_TYPE_DISK:
        case ENTRY_TYPE_EMULATOR:
        case ENTRY_TYPE_ARCHIVED: return STL_DEFAULT;
        case ENTRY_TYPE_SAVE: return STL_GREEN;
        case ENTRY_TYPE_IMAGE:
        case ENTRY_TYPE_MUSIC: return STL_BLUE;
        case ENTRY_TYPE_TEXT:
        case ENTRY_TYPE_PLAYLIST:
        case ENTRY_TYPE_ARCHIVE: return STL_ORANGE;
        default: return STL_GRAY;
    }
}

void browser_entry_get_row (void *arg, int index, list_row_t *row) {
    menu_t *menu = arg;
    entry_t *entry = &menu->browser.list[index];
    browser_entry_get_title(menu, entry, row->text, sizeof(row->text));
    row->style = get_style(entry->type);
    row->is_folder = entry->type == ENTRY_TYPE_DIR || entry->type == ENTRY_TYPE_PLAYLIST;
    if (browser_entry_is_game(entry)) {
        row->game = entry->game;
        game_name_get_version(entry->name, row->note, sizeof(row->note));
        library_index_tell_apart(entry->game, !entry->path, row->note, sizeof(row->note));
        time_text_days_ago(entry->last_played, menu->current_time, row->detail, sizeof(row->detail));
        row->system = game_type_get_system(entry->name);
    } else if (entry->type == ENTRY_TYPE_DIR) {
        strcpy(row->detail, "Folder");
        // Comparing the name with all systems takes 1.5 ms per frame for a whole list.
        if (!entry->knows_system) {
            entry->system = game_type_get_folder_system(entry->name);
            entry->knows_system = true;
        }
        row->system = entry->system;
    } else if (entry->is_old) {
        row->style = STL_GRAY;
        strcpy(row->detail, "Convert again");
    } else if (entry->type == ENTRY_TYPE_PLAYLIST) {
        char *extension = strrchr(row->text, '.');
        if (extension && strncasecmp(extension, ".m3u", 4) == 0) {
            *extension = '\0';
        }
        strcpy(row->detail, "Playlist");
    }
    if (entry->type == ENTRY_TYPE_MUSIC && menu->browser.picker == BROWSER_PICKER_SONGS) {
        char *extension = strrchr(row->text, '.');
        if (extension && extension != row->text) {
            *extension = '\0';
        }
    }
}
