/**
 * @file file_list.c
 * @brief A list of rows with a selected one, for files and games
 * @ingroup ui_components
 */

#include <string.h>

#include "../ui_components.h"
#include "../fonts.h"
#include "../ui_clock.h"
#include "constants.h"

#define LIST_X          (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL)
#define LIST_WIDTH      (VISIBLE_AREA_WIDTH - LIST_SCROLLBAR_WIDTH - (2 * TEXT_MARGIN_HORIZONTAL))
#define DETAIL_GAP      (12)
#define CHAR_WIDTH      (9.2f)  // All characters of the default font are as wide, a bit less than this

static bool selected_row_shimmer_enabled = true;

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
static void make_room_for_note(list_row_t *row, int max_chars) {
    int room = max_chars - count_chars(row->note) - 3;
    if (!row->note[0] || room < max_chars / 2 || count_chars(row->text) <= room + 1) {
        return;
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

/** Build one column of text. Rows without text stay empty. Returns NULL if all are. */
static rdpq_paragraph_t *build_column(const list_row_t *rows, int count, int selected, bool details, const rdpq_textparms_t *parms) {
    menu_font_style_t selected_style = selected_shimmer_style();
    int chars = 0;
    rdpq_paragraph_builder_begin(parms, FNT_DEFAULT, NULL);
    for (int i = 0; i < count; i++) {
        const list_row_t *row = &rows[i];
        const char *text = details ? row->detail : row->text;
        if (i > 0) {
            rdpq_paragraph_builder_newline();
        }
        rdpq_paragraph_builder_style(i == selected ? selected_style : details ? row->detail_style : row->style);
        rdpq_paragraph_builder_span(text, strlen(text));
        chars += strlen(text);
        if (!details && row->note[0]) {
            rdpq_paragraph_builder_style(STL_GRAY);
            rdpq_paragraph_builder_span("  ", 2);
            rdpq_paragraph_builder_span(row->note, strlen(row->note));
        }
    }
    rdpq_paragraph_t *column = rdpq_paragraph_builder_end();
    if (chars == 0) {
        rdpq_paragraph_free(column);
        return NULL;
    }
    return column;
}

void ui_components_list_draw(int top, int count, int selected, list_get_row_t get_row, void *arg) {
    static int row_height = 18;     // Of the default font. Measured in every frame, for the next one.
    static list_row_t rows[LIST_ENTRIES];

    if (count <= 0) {
        return;
    }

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
        get_row(arg, first + i, &rows[i]);
    }

    // Invisible pixels behind the text are only needed with anti-aliasing, and cost as much as visible ones.
    rdpq_paragraph_t *details = build_column(rows, visible, selected - first, true, &(rdpq_textparms_t) {
        .width = LIST_WIDTH, .height = DISPLAY_HEIGHT, .align = ALIGN_RIGHT, .wrap = WRAP_ELLIPSES, .disable_aa_fix = true,
    });
    int names_width = LIST_WIDTH;
    for (int i = 0; details && i < details->nchars; i++) {
        // The bounding box can't be used, it starts at 0 when a row is empty.
        if (details->chars[i].x - DETAIL_GAP < names_width) {
            names_width = details->chars[i].x - DETAIL_GAP;
        }
    }
    for (int i = 0; i < visible; i++) {
        make_room_for_note(&rows[i], names_width / CHAR_WIDTH);
    }
    rdpq_paragraph_t *names = build_column(rows, visible, selected - first, false, &(rdpq_textparms_t) {
        .width = names_width, .height = DISPLAY_HEIGHT, .wrap = WRAP_ELLIPSES, .disable_aa_fix = true,
    });

    bool has_scrollbar = count > visible;
    int right = VISIBLE_AREA_X1 - (has_scrollbar ? LIST_SCROLLBAR_WIDTH : 0);
    if (selected >= 0) {
        ui_components_box_draw(VISIBLE_AREA_X0, y + ((selected - first) * row_height), right,
            y + ((selected - first + 1) * row_height), ui_components_file_list_highlight_color());
    }
    ui_components_fill_begin();
    for (int i = 0; i < visible; i++) {
        int width = rows[i].bar * (right - VISIBLE_AREA_X0);
        if (width > 0) {
            ui_components_fill_rect(VISIBLE_AREA_X0, y + (i * row_height) + 1, VISIBLE_AREA_X0 + width,
                y + ((i + 1) * row_height) - 1, ui_components_list_bar_color(i == selected - first));
        }
    }
    ui_components_fill_end();
    if (has_scrollbar) {
        ui_components_scrollbar_draw(LIST_SCROLLBAR_X, y - 2, LIST_SCROLLBAR_WIDTH, bottom - y + 2, selected, count, visible);
    }

    rdpq_set_scissor(VISIBLE_AREA_X0, y, right, bottom);
    if (names) {
        rdpq_paragraph_render(names, LIST_X, y);
        int measured = visible > 1 ? (int)(names->bbox.y1 - names->bbox.y0 - 1) / visible : row_height;
        row_height = measured > 0 ? measured : row_height;
        rdpq_paragraph_free(names);
    }
    if (details) {
        rdpq_paragraph_render(details, LIST_X, y);
        rdpq_paragraph_free(details);
    }
    rdpq_set_scissor(0, 0, display_get_width(), display_get_height());
}

void ui_components_list_draw_letter(char letter, int count, int selected) {
    const int width = 44;
    const int height = 34;
    int top = VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS;
    int x = VISIBLE_AREA_X1 - LIST_SCROLLBAR_WIDTH - width - 4;
    int y = top + (count > 1 ? (LAYOUT_ACTIONS_SEPARATOR_Y - top - height) * selected / (count - 1) : 0);
    ui_components_box_draw(x, y, x + width, y + height, ui_components_list_bar_color(true));
    rdpq_text_printn(&(rdpq_textparms_t) {
        .width = width, .height = height, .align = ALIGN_CENTER, .valign = VALIGN_CENTER, .disable_aa_fix = true,
    }, FNT_DEFAULT, x, y, &letter, 1);
}
