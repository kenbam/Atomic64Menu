/**
 * @file file_list.c
 * @brief A list of rows with a selected one, for files and games
 * @ingroup ui_components
 */

#include <string.h>

#include "../ui_components.h"
#include "../fonts.h"
#include "../look.h"
#include "../ui_clock.h"
#include "constants.h"

#define LIST_X          (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL)
#define LIST_WIDTH      (VISIBLE_AREA_WIDTH - LIST_SCROLLBAR_WIDTH - (2 * TEXT_MARGIN_HORIZONTAL))
#define DETAIL_GAP      (12)

static bool selected_row_shimmer_enabled = true;

static menu_font_style_t selected_shimmer_style(void) {
    static const menu_font_style_t cycle[] = {
        STL_RED, STL_ORANGE, STL_YELLOW, STL_GREEN, STL_BLUE, STL_DEFAULT
    };
    if (!selected_row_shimmer_enabled || look_has_steady_rows()) {
        return STL_DEFAULT;
    }
    return cycle[(ui_clock_ticks() / 4) % (sizeof(cycle) / sizeof(cycle[0]))];
}

void ui_components_set_selected_row_shimmer(bool enabled) {
    selected_row_shimmer_enabled = enabled;
}

void ui_components_list_format_date(char *out, size_t size, int64_t date, int64_t now) {
    if (date <= 0) {
        out[0] = '\0';
        return;
    }
    if (now <= 0) {
        snprintf(out, size, "Played");
        return;
    }
    int days = now > date ? (now - date) / (24 * 60 * 60) : 0;
    if (days < 1) {
        snprintf(out, size, "Today");
    } else if (days < 14) {
        snprintf(out, size, "%dd ago", days);
    } else if (days < 60) {
        snprintf(out, size, "%dw ago", days / 7);
    } else {
        snprintf(out, size, "%dmo ago", days / 30);
    }
}

static int count_chars(const char *text) {
    int count = 0;
    for (; *text; text++) {
        count += (*text & 0xC0) != 0x80;
    }
    return count;
}

/** Shorten the text so that the note fits behind it. The start of a name is enough to know the game, not the version. */
static int count_chars_until (const char *text, int length) {
    int count = 0;
    for (int i = 0; i < length; i++) {
        count += (text[i] & 0xC0) != 0x80;
    }
    return count;
}

static void make_room_for_note(list_row_t *row, int max_chars) {
    int room = max_chars - count_chars(row->note) - 3;
    if (!row->note[0] || room < max_chars / 2 || (!look_is_active() && count_chars(row->text) <= room + 1)) {
        return;
    }
    if (look_is_active()) {
        // Its letters are not equally wide.
        float width = (max_chars * FONT_CHAR_WIDTH) - fonts_get_width(row->note) - fonts_get_width("  …") - 8;
        if (fonts_get_width(row->text) <= width) {
            return;
        }
        for (room = 0; row->text[room]; room++) {
            char next = row->text[room];
            row->text[room] = '\0';
            bool is_full = fonts_get_width(row->text) > width;
            row->text[room] = next;
            if (is_full) {
                break;
            }
        }
        room = count_chars_until(row->text, room) - 1;
    }
    char *end = row->text;
    while (room > 0 || (*end & 0xC0) == 0x80) {
        room -= (*end & 0xC0) != 0x80;
        end++;
    }
    while (end > row->text && end[-1] == ' ') {
        end--;
    }
    snprintf(end, sizeof(row->text) - (end - row->text), "…");
}

void ui_components_list_draw(int top, int count, int selected, list_get_row_t get_row, void *arg) {
    static list_row_t rows[LIST_ENTRIES];

    if (count <= 0) {
        return;
    }
    if (!top && look_is_screen(LOOK_LIST)) {
        look_draw_list(count, selected, get_row, arg);
        return;
    }

    int row_height = fonts_get_line_height();
    int y = (top ? top : VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS) + 2;
    int bottom = LAYOUT_ACTIONS_SEPARATOR_Y;
    int visible = (bottom - y) / row_height;
    if (visible > LIST_ENTRIES) {
        visible = LIST_ENTRIES;
    }
    if (visible > count) {
        visible = count;
    }
    int first = selected - (visible / 2);
    if (first > count - visible) {
        first = count - visible;
    }
    if (first < 0) {
        first = 0;
    }

    for (int i = 0; i < visible; i++) {
        // Clearing the whole row takes a measurable part of the frame.
        rows[i].text[0] = rows[i].note[0] = rows[i].detail[0] = '\0';
        rows[i].style = STL_DEFAULT;
        rows[i].detail_style = STL_GRAY;
        rows[i].bar = 0;
        rows[i].game = -1;
        rows[i].is_folder = false;
        get_row(arg, first + i, &rows[i]);
    }

    float detail_width = 0;
    for (int i = 0; i < visible; i++) {
        float width = fonts_get_width(rows[i].detail);
        detail_width = width > detail_width ? width : detail_width;
    }
    int text_width = LIST_WIDTH - (detail_width > 0 ? detail_width + DETAIL_GAP : 0);

    bool has_scrollbar = count > visible;
    int right = VISIBLE_AREA_X1 - (has_scrollbar ? LIST_SCROLLBAR_WIDTH : 0);
    if (selected >= 0) {
        ui_components_box_draw(VISIBLE_AREA_X0, y + ((selected - first) * row_height), right,
            y + ((selected - first + 1) * row_height), ui_components_file_list_highlight_color());
    }
    for (int i = 0; i < visible; i++) {
        int width = rows[i].bar * (right - VISIBLE_AREA_X0);
        if (width > 0) {
            canvas_fill(VISIBLE_AREA_X0, y + (i * row_height) + 1, VISIBLE_AREA_X0 + width,
                y + ((i + 1) * row_height) - 1, ui_components_list_bar_color(i == selected - first));
        }
    }
    if (has_scrollbar) {
        ui_components_scrollbar_draw(LIST_SCROLLBAR_X, y - 2, LIST_SCROLLBAR_WIDTH, bottom - y + 2, selected, count, visible);
    }

    canvas_set_clip(VISIBLE_AREA_X0, y, right, bottom);
    menu_font_style_t selected_style = selected_shimmer_style();
    for (int i = 0; i < visible; i++) {
        list_row_t *row = &rows[i];
        bool is_selected = i == selected - first;
        int row_y = y + (i * row_height);
        make_room_for_note(row, text_width / FONT_CHAR_WIDTH);
        canvas_line(is_selected ? selected_style : row->style, ALIGN_LEFT, LIST_X, row_y, text_width, row->text, row->note);
        canvas_line(is_selected ? selected_style : row->detail_style, ALIGN_RIGHT, LIST_X, row_y, LIST_WIDTH, row->detail, NULL);
    }
    canvas_reset_clip();
}

void ui_components_list_draw_letter(char letter, int top, int count, int selected) {
    if (look_is_screen(LOOK_LIST)) {
        look_draw_letter(letter);
        return;
    }
    const int width = 44;
    const int height = 34;
    top += VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS;
    int x = VISIBLE_AREA_X1 - LIST_SCROLLBAR_WIDTH - width - 4;
    int y = top + (count > 1 ? (LAYOUT_ACTIONS_SEPARATOR_Y - top - height) * selected / (count - 1) : 0);
    ui_components_box_draw(x, y, x + width, y + height, ui_components_list_bar_color(true));
    canvas_text(&(rdpq_textparms_t) {
        .width = width, .height = height, .align = ALIGN_CENTER, .valign = VALIGN_CENTER, .disable_aa_fix = true,
    }, x, y, &letter, 1);
}
