/**
 * @file pak_ui.c
 * @brief What the Controller Pak screens have in common
 * @ingroup view
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "../sound.h"
#include "../ui_components/constants.h"
#include "../virtual_pak.h"
#include "pak_ui.h"
#include "utils/fs.h"

#define HEADING_LINES       (3)
#define LINE_HEIGHT         (19)
#define READ_ATTEMPTS       (3)
#define PROGRESS_INTERVAL   (50)    // ms

static pak_reader_t reader;


pak_reader_t *pak_ui_reader (void) {
    return &reader;
}

void pak_ui_reader_start (int port) {
    reader.port = port;
    reader.state = PAK_SLOT_READING;
    reader.page = 0;
    reader.errors = 0;
    memset(&reader.contents, 0, sizeof(reader.contents));
}

void pak_ui_reader_move (int direction) {
    pak_ui_reader_start((reader.port + direction + JOYPAD_PORT_COUNT) % JOYPAD_PORT_COUNT);
}

/** Large paks have a header of up to 32 KB, most have 1 KB. */
static bool resize_header (int banks) {
    uint8_t *header = realloc(reader.header, PAK_HEADER_PAGES(banks) * PAK_PAGE_SIZE);
    if (header) {
        reader.header = header;
    }
    return header != NULL;
}

static pak_slot_state_t get_empty_state (int port) {
    if (!joypad_is_connected((joypad_port_t)port)) {
        return PAK_SLOT_NO_CONTROLLER;
    }
    switch (joypad_get_accessory_type((joypad_port_t)port)) {
        case JOYPAD_ACCESSORY_TYPE_NONE: return PAK_SLOT_EMPTY;
        case JOYPAD_ACCESSORY_TYPE_RUMBLE_PAK: return PAK_SLOT_RUMBLE_PAK;
        default: return PAK_SLOT_OTHER;
    }
}

void pak_ui_reader_poll (void) {
    if (!pak_io_is_present(reader.port)) {
        pak_ui_reader_start(reader.port);
        reader.state = get_empty_state(reader.port);
        return;
    }
    if (reader.state >= PAK_SLOT_NO_CONTROLLER && reader.state <= PAK_SLOT_OTHER) {
        pak_ui_reader_start(reader.port);
    }
    if (reader.state != PAK_SLOT_READING) {
        return;
    }

    if (reader.page == 0 && !resize_header(1)) {
        reader.state = PAK_SLOT_UNREADABLE;
        return;
    }
    if (pak_io_read(reader.port, reader.page, 1, reader.header + (reader.page * PAK_PAGE_SIZE), NULL, NULL) != PAK_OK) {
        if (++reader.errors >= READ_ATTEMPTS) {
            reader.state = PAK_SLOT_UNREADABLE;
        }
        return;
    }
    reader.page++;

    if (reader.page == 1 && virtual_pak_owns_label(reader.header)) {
        reader.state = PAK_SLOT_VIRTUAL;
        return;
    }
    // All of the header is needed to notice later that it's another pak, even if this one is broken.
    int banks = pak_image_banks(reader.header);
    if (reader.page == 1 && banks > 1 && !resize_header(banks)) {
        reader.state = PAK_SLOT_UNREADABLE;
        return;
    }
    if (reader.page >= PAK_HEADER_PAGES(banks > 0 ? banks : 1)) {
        reader.state = pak_image_list(reader.header, &reader.contents) ? PAK_SLOT_READY : PAK_SLOT_DAMAGED;
    }
}

const char *pak_ui_count_saves (int count) {
    static char text[24];
    snprintf(text, sizeof(text), "%d save%s", count, count == 1 ? "" : "s");
    return text;
}

void pak_ui_reader_describe (char *out, size_t out_len, menu_font_style_t *style) {
    const char *text = "";
    *style = STL_ORANGE;
    switch (reader.state) {
        case PAK_SLOT_READING: text = "Reading..."; *style = STL_DEFAULT; break;
        case PAK_SLOT_NO_CONTROLLER: text = "Not connected"; break;
        case PAK_SLOT_EMPTY: text = "No Controller Pak"; break;
        case PAK_SLOT_RUMBLE_PAK: text = "Rumble Pak"; break;
        case PAK_SLOT_OTHER: text = "Not a Controller Pak"; break;
        case PAK_SLOT_UNREADABLE: text = "Can't be read"; break;
        case PAK_SLOT_DAMAGED: text = "Damaged or never used"; break;
        case PAK_SLOT_VIRTUAL: text = "Holds a virtual pak"; break;
        case PAK_SLOT_READY:
            *style = STL_GREEN;
            snprintf(out, out_len, "%s, %d of %d pages free",
                pak_ui_count_saves(reader.contents.count), reader.contents.free_pages, reader.contents.total_pages);
            return;
    }
    snprintf(out, out_len, "%s", text);
}

void pak_ui_list_move (menu_t *menu, int count, int *selected) {
    int step = menu->actions.go_fast ? 10 : 1;
    int target = *selected;
    if (menu->actions.go_up) {
        target -= step;
    } else if (menu->actions.go_down) {
        target += step;
    }
    if (target >= count) {
        target = count - 1;
    }
    if (target < 0) {
        target = 0;
    }
    if (target != *selected) {
        *selected = target;
        sound_play_effect(SFX_CURSOR);
    }
}

static rdpq_paragraph_t *build_column (int first, int count, int selected, pak_ui_row_t row, bool right) {
    int width = VISIBLE_AREA_WIDTH - LIST_SCROLLBAR_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2);
    fonts_begin(
        &(rdpq_textparms_t) {
            .width = right ? width : width - 155,
            .height = PAK_UI_ROWS * LINE_HEIGHT,
            .align = right ? ALIGN_RIGHT : ALIGN_LEFT,
            .wrap = WRAP_ELLIPSES,
            .line_spacing = TEXT_LINE_SPACING_ADJUST,
        }
    );
    for (int i = 0; i < count; i++) {
        char columns[2][160] = { "", "" };
        row(first + i, columns[0], sizeof(columns[0]), columns[1], sizeof(columns[1]));
        if (i > 0) {
            rdpq_paragraph_builder_newline();
        }
        fonts_add(first + i == selected ? ui_components_selected_row_style(STL_DEFAULT) : STL_DEFAULT, columns[right], strlen(columns[right]));
    }
    return fonts_end();
}

void pak_ui_list_draw (int count, int selected, pak_ui_row_t row) {
    if (count <= 0) {
        return;
    }
    int first = selected - (PAK_UI_ROWS / 2);
    if (first > count - PAK_UI_ROWS) {
        first = count - PAK_UI_ROWS;
    }
    if (first < 0) {
        first = 0;
    }
    int visible = count - first < PAK_UI_ROWS ? count - first : PAK_UI_ROWS;
    int x = VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL;
    int y = VISIBLE_AREA_Y0 + TEXT_MARGIN_VERTICAL + TEXT_OFFSET_VERTICAL + (HEADING_LINES * LINE_HEIGHT);

    rdpq_paragraph_t *left = build_column(first, visible, selected, row, false);
    rdpq_paragraph_t *right = build_column(first, visible, selected, row, true);
    if (selected >= 0) {
        int height = (left->bbox.y1 - left->bbox.y0) / visible;
        int row_y = y + ((selected - first) * height);
        ui_components_selected_row_draw(VISIBLE_AREA_X0, row_y, VISIBLE_AREA_X1, row_y + height);
    }
    canvas_paragraph(left, x, y, true);
    canvas_paragraph(right, x, y, true);

    if (count > PAK_UI_ROWS) {
        ui_components_scrollbar_draw(LIST_SCROLLBAR_X, y, LIST_SCROLLBAR_WIDTH, LAYOUT_ACTIONS_SEPARATOR_Y - y, selected, count, PAK_UI_ROWS);
    }
}

static const pak_contents_t *drawn_contents;

static void contents_row (int index, char *left, size_t left_size, char *right, size_t right_size) {
    const pak_note_t *note = &drawn_contents->notes[index];
    snprintf(left, left_size, "%s", note->name[0] ? note->name : note->game_code);
    if (note->pages < 0) {
        snprintf(right, right_size, "damaged");
    } else {
        snprintf(right, right_size, "%d page%s", note->pages, note->pages == 1 ? "" : "s");
    }
}

void pak_ui_contents_draw (const pak_contents_t *contents, int selected) {
    drawn_contents = contents;
    pak_ui_list_draw(contents->count, selected, contents_row);
}

void pak_ui_progress (float progress, const char *message) {
    // The pak must not wait for the screen.
    static uint32_t last_draw = 0;
    if ((uint32_t)TICKS_SINCE(last_draw) < (uint32_t)TICKS_FROM_MS(PROGRESS_INTERVAL)) {
        return;
    }
    surface_t *display = canvas_try_get_display();
    if (display) {
        last_draw = TICKS_READ();
        canvas_begin(display);
        ui_components_background_draw();
        ui_components_loader_draw(progress, message);
        canvas_show();
    }
}

const char *pak_ui_short_path (const char *path) {
    const char *start = strip_fs_prefix((char *)path);
    return *start == '/' ? start + 1 : start;
}
