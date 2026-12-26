/**
 * @file file_list.c
 * @brief Implementation of the file list UI component.
 * @ingroup ui_components
 */

#include <stdlib.h>

#include "../ui_components.h"
#include "../fonts.h"
#include "../ui_clock.h"
#include "constants.h"

/**
 * @brief Icon string for directory entries in the file list.
 */
static const char *directory_icon = "[DIR]";
// static const char *archive_icon = "[Zip] ";
// static const char *rom_icon = "[Rom] ";
// static const char *disk_icon = "[Disk] ";
// static const char *music_icon = "[Mp3] ";
// static const char *text_icon = "[Txt] ";
// static const char *image_icon = "[Png] ";
// static const char *save_icon = "[Save] ";
// static const char *other_icon = "[?] ";

#define NAME_WIDTH              (FILE_LIST_MAX_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2))
#define SECOND_COLUMN_WIDTH     (VISIBLE_AREA_WIDTH - LIST_SCROLLBAR_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2) - NAME_WIDTH)

static bool selected_row_shimmer_enabled = true;
static playtime_db_t *file_list_playtime_db = NULL;
static time_t file_list_now = 0;
static int file_list_top_inset = 0;

static menu_font_style_t selected_shimmer_style(void) {
    static const menu_font_style_t cycle[] = {
        STL_RED, STL_ORANGE, STL_YELLOW, STL_GREEN, STL_BLUE, STL_DEFAULT
    };
    if (!selected_row_shimmer_enabled) {
        return STL_DEFAULT;
    }
    return cycle[(ui_clock_ticks() / 4) % (sizeof(cycle) / sizeof(cycle[0]))];
}

void ui_components_set_selected_row_shimmer(bool enabled) {
    selected_row_shimmer_enabled = enabled;
}

void ui_components_set_file_list_last_played_context(playtime_db_t *db, time_t now) {
    file_list_playtime_db = db;
    file_list_now = now;
}

void ui_components_set_file_list_top_inset(int inset_pixels) {
    if (inset_pixels < 0) {
        inset_pixels = 0;
    }
    if (inset_pixels > 120) {
        inset_pixels = 120;
    }
    file_list_top_inset = inset_pixels;
}

/**
 * @brief Format the file size into a human-readable string.
 *
 * @param buffer Buffer to store the formatted string.
 * @param size Size of the file in bytes.
 * @return Number of characters written to the buffer.
 */
__attribute__((unused))
static int format_file_size(char *buffer, size_t buf_size, int64_t size) {
    if (size < 0) {
        return snprintf(buffer, buf_size, "unknown");
    } else if (size == 0) {
        return snprintf(buffer, buf_size, "empty");
    } else if (size < 8 * 1024) {
        return snprintf(buffer, buf_size, "%lld B", size);
    } else if (size < 4 * 1024 * 1024) {
        return snprintf(buffer, buf_size, "%lld kB", size / 1024);
    } else if (size < 1 * 1024 * 1024 * 1024) {
        return snprintf(buffer, buf_size, "%lld MB", size / 1024 / 1024);
    } else {
        return snprintf(buffer, buf_size, "%lld GB", size / 1024 / 1024 / 1024);
    }
}

static int format_last_played(char *buffer, size_t buf_size, const entry_t *entry) {
    if (!buffer || !entry) {
        return snprintf(buffer, buf_size, "--");
    }

    if (entry->type != ENTRY_TYPE_ROM && entry->type != ENTRY_TYPE_DISK && entry->type != ENTRY_TYPE_EMULATOR) {
        return snprintf(buffer, buf_size, "--");
    }

    if (entry->last_played <= 0) {
        buffer[0] = '\0';
        return 0;
    }
    if (file_list_now <= 0) {
        return snprintf(buffer, buf_size, "Played");
    }

    int64_t delta = (int64_t)file_list_now - (int64_t)entry->last_played;
    if (delta < 0) {
        delta = 0;
    }
    if (delta < 86400) {
        return snprintf(buffer, buf_size, "Today");
    }
    if (delta < (86400 * 7)) {
        return snprintf(buffer, buf_size, "%lldd ago", (long long)(delta / 86400));
    }
    if (delta < (86400 * 30)) {
        return snprintf(buffer, buf_size, "%lldw ago", (long long)(delta / (86400 * 7)));
    }
    return snprintf(buffer, buf_size, "%lldmo ago", (long long)(delta / (86400 * 30)));
}

static menu_font_style_t entry_style(const entry_t *entry) {
    switch (entry->type) {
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

/**
 * @brief Draw the file list UI component.
 *
 * @param list Pointer to the list of file entries.
 * @param entries Number of entries in the list.
 * @param selected Index of the currently selected entry.
 */
static void ui_components_file_list_draw_internal(entry_t *list, const int *indices, int entries, int selected) {
    menu_font_style_t shimmer_style = selected_shimmer_style();

    const int nominal_row_height = 19;
    int starting_position = 0;
    int list_x = VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL;
    int list_y = VISIBLE_AREA_Y0 + TEXT_MARGIN_VERTICAL + TAB_HEIGHT + TEXT_OFFSET_VERTICAL + file_list_top_inset;
    int list_bottom = LAYOUT_ACTIONS_SEPARATOR_Y - TEXT_MARGIN_VERTICAL;
    int list_height = list_bottom - list_y;
    if (list_height < 0) {
        list_height = 0;
    }

    if (selected < 0) {
        selected = 0;
    } else if (selected >= entries && entries > 0) {
        selected = entries - 1;
    }

    int max_visible_entries = list_height / nominal_row_height;
    if (max_visible_entries < 1) {
        max_visible_entries = 1;
    } else if (max_visible_entries > LIST_ENTRIES) {
        max_visible_entries = LIST_ENTRIES;
    }

    if (entries > max_visible_entries && selected >= (max_visible_entries / 2)) {
        starting_position = selected - (max_visible_entries / 2);
        if (starting_position >= entries - max_visible_entries) {
            starting_position = entries - max_visible_entries;
        }
    }

    int visible_entries = entries - starting_position;
    if (visible_entries > max_visible_entries) {
        visible_entries = max_visible_entries;
    }
    if (visible_entries < 0) {
        visible_entries = 0;
    }

    ui_components_list_scrollbar_draw(selected, entries, max_visible_entries);

    if (entries == 0) {
        ui_components_main_text_draw(STL_GRAY, ALIGN_CENTER, VALIGN_CENTER, "Nothing here.");
    } else {
        int line_height = fonts_get_line_height();
        int highlight_y = list_y + ((selected - starting_position) * line_height);

        canvas_set_clip(list_x, list_y, VISIBLE_AREA_X1 - TEXT_MARGIN_HORIZONTAL, list_bottom);
        ui_components_box_draw(
            FILE_LIST_HIGHLIGHT_X,
            highlight_y,
            FILE_LIST_HIGHLIGHT_X + FILE_LIST_HIGHLIGHT_WIDTH,
            highlight_y + line_height,
            ui_components_file_list_highlight_color()
        );

        for (int i = 0; i < visible_entries; i++) {
            int entry_index = starting_position + i;
            entry_t *entry = &list[indices ? indices[entry_index] : entry_index];
            int y = list_y + (i * line_height);
            bool is_selected = entry_index == selected;

            // Playlists typically have unknown entry sizes; last-played is higher-value.
            char second_col[20];
            if (entry->type != ENTRY_TYPE_DIR) {
                format_last_played(second_col, sizeof(second_col), entry);
            }
            canvas_line(is_selected ? shimmer_style : entry_style(entry), ALIGN_LEFT, list_x, y, NAME_WIDTH, entry->name);
            canvas_line(
                is_selected ? shimmer_style : STL_DEFAULT, ALIGN_RIGHT, list_x + NAME_WIDTH, y, SECOND_COLUMN_WIDTH,
                entry->type == ENTRY_TYPE_DIR ? directory_icon : second_col
            );
        }
        canvas_reset_clip();
    }
}

void ui_components_file_list_draw(entry_t *list, int entries, int selected) {
    ui_components_file_list_draw_internal(list, NULL, entries, selected);
}

void ui_components_file_list_draw_indexed(entry_t *list, const int *indices, int entries, int selected) {
    ui_components_file_list_draw_internal(list, indices, entries, selected);
}
