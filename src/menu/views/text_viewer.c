/**
 * @file text_viewer.c
 * @brief Text Viewer component implementation
 * @ingroup ui_components
 */

#include <stdio.h>
#include <sys/stat.h>

#include "../look.h"
#include "../ui_components/constants.h"
#include "../fonts.h"
#include "../sound.h"
#include "utils/memory.h"
#include "utils/utils.h"
#include "views.h"

#define MAX_FILE_SIZE KiB(128)
#define TEXT_VIEWER_CONTENT_WIDTH   (VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2))
#define TEXT_VIEWER_LINE_HEIGHT     (18)
#define TEXT_VIEWER_LINES           (20)
#define TEXT_VIEWER_CONTENT_HEIGHT  (TEXT_VIEWER_LINES * TEXT_VIEWER_LINE_HEIGHT)
// rdpq_paragraph asserts at 2048 pixels, so long files are laid out in sections.
#define TEXT_VIEWER_SECTION_HEIGHT  (2040)
#define TEXT_VIEWER_SECTION_COST    (1600)
#define TEXT_VIEWER_LINE_COST       (16)
#define TEXT_VIEWER_SCROLL_STEP     (TEXT_VIEWER_LINE_HEIGHT)

/** @brief Part of the text */
typedef struct {
    rdpq_paragraph_t *paragraph; /**< Wrapped layout */
    int y; /**< Position of the first line in the whole text */
    int height; /**< Height of the wrapped lines */
} text_section_t;

/** @brief Text file structure */
typedef struct {
    text_section_t *sections; /**< Sections from top to bottom */
    int section_count; /**< Number of sections */
    float ascent; /**< Position of the first baseline in a section */
    int height; /**< Height of the whole text */
    int lines; /**< Approximate number of wrapped display lines */
    int current_line; /**< Current wrapped display line */
    int offset; /**< Pixel offset in the rendered text */
    int max_offset; /**< Maximum pixel offset */
    bool vertical_scroll_possible; /**< Flag indicating if vertical scroll is possible */
} text_file_t;

static text_file_t *text;

static void recalculate_scroll_state (void) {
    int total_height = MAX(text->height, TEXT_VIEWER_CONTENT_HEIGHT);

    text->max_offset = total_height - TEXT_VIEWER_CONTENT_HEIGHT;
    text->lines = (total_height + TEXT_VIEWER_SCROLL_STEP - 1) / TEXT_VIEWER_SCROLL_STEP;
    text->vertical_scroll_possible = (text->max_offset > 0);
}

static const rdpq_textparms_t section_parms = {
    .style_id = STL_DEFAULT,
    .width = TEXT_VIEWER_CONTENT_WIDTH,
    .height = TEXT_VIEWER_SECTION_HEIGHT,
    .align = ALIGN_LEFT,
    .valign = VALIGN_TOP,
    .wrap = WRAP_WORD,
    .line_spacing = TEXT_LINE_SPACING_ADJUST,
};

/**
 * @brief Find where to split a line that is too long for one section.
 *
 * @param line Line longer than TEXT_VIEWER_SECTION_COST.
 * @return int Length of the first part.
 */
static int split_long_line (const char *line) {
    for (int length = TEXT_VIEWER_SECTION_COST; length > TEXT_VIEWER_SECTION_COST / 2; length--) {
        if (line[length] == ' ') {
            return length;
        }
    }
    int length = TEXT_VIEWER_SECTION_COST;
    while (length > TEXT_VIEWER_SECTION_COST - 4 && ((uint8_t)line[length] & 0xC0) == 0x80) {
        length--;
    }
    return length;
}

/**
 * @brief Lay out the start of the text as a new section.
 *
 * @param contents Text to lay out.
 * @param end End of the text.
 * @return const char* First character after the section, or NULL if out of memory.
 */
static const char *add_section (const char *contents, const char *end) {
    if (!memory_is_free(KiB(64))) {     // libdragon stops the console if it can't lay out the text. A section takes up to 13 KB.
        return NULL;
    }
    text_section_t *sections = realloc(text->sections, (text->section_count + 1) * sizeof(text_section_t));
    if (!sections) {
        return NULL;
    }
    text->sections = sections;

    // The builder takes plain text, "^" and "$" have no special meaning.
    rdpq_paragraph_builder_begin(&section_parms, FNT_DEFAULT, NULL);
    rdpq_paragraph_builder_style(look_page_style(STL_DEFAULT));
    int cost = 0;
    while (contents < end && cost < TEXT_VIEWER_SECTION_COST) {
        const char *newline = memchr(contents, '\n', end - contents);
        int length = (newline ? newline : end) - contents;
        const char *next = newline ? newline + 1 : end;
        if (length > TEXT_VIEWER_SECTION_COST) {
            length = split_long_line(contents);
            next = contents + length;
        }
        if (cost > 0 && cost + length > TEXT_VIEWER_SECTION_COST) {
            break;
        }
        cost += length + TEXT_VIEWER_LINE_COST;
        if (length > 0 && contents[length - 1] == '\r') {
            length--;
        }
        rdpq_paragraph_builder_span(contents, length);
        rdpq_paragraph_builder_newline();
        contents = next;
    }

    rdpq_paragraph_t *paragraph = rdpq_paragraph_builder_end();
    rdpq_paragraph_t *trimmed = realloc(paragraph, sizeof(rdpq_paragraph_t) + (sizeof(rdpq_paragraph_char_t) * (paragraph->nchars + 1)));
    if (trimmed) {
        paragraph = trimmed;
        paragraph->capacity = paragraph->nchars;
    }

    text_section_t *section = &text->sections[text->section_count++];
    section->paragraph = paragraph;
    section->y = text->height;
    // Every section ends with a newline, so only the ascent of the next line is too much.
    section->height = paragraph->advance_y - text->ascent;
    text->height += section->height;
    return contents;
}

/**
 * @brief Perform vertical scroll in the text file.
 * 
 * @param lines Number of wrapped display lines to scroll.
 */
static void perform_vertical_scroll (int lines) {
    if (!text || !text->vertical_scroll_possible) {
        return;
    }

    int next_offset = text->offset + (lines * TEXT_VIEWER_SCROLL_STEP);
    if (next_offset < 0) {
        next_offset = 0;
    }
    if (next_offset > text->max_offset) {
        next_offset = text->max_offset;
    }

    text->offset = next_offset;
    text->current_line = text->offset / TEXT_VIEWER_SCROLL_STEP;
}

/**
 * @brief Process user actions for the text viewer.
 * 
 * @param menu Pointer to the menu structure.
 */
static void process (menu_t *menu) {
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER;
    } else if (text) {
        if (menu->actions.go_up) {
            perform_vertical_scroll(menu->actions.go_fast ? -10 : -1);
        } else if (menu->actions.go_down) {
            perform_vertical_scroll(menu->actions.go_fast ? 10 : 1);
        }
    }
}

/**
 * @brief Draw the text viewer.
 * 
 * @param menu Pointer to the menu structure.
 * @param d Pointer to the display surface.
 */
static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();

    ui_components_layout_draw();

    if (text) {
        int x = VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL;
        int y = VISIBLE_AREA_Y0 + TEXT_MARGIN_VERTICAL + TEXT_OFFSET_VERTICAL;
        int clip_x1 = x + TEXT_VIEWER_CONTENT_WIDTH;
        int clip_y1 = y + TEXT_VIEWER_CONTENT_HEIGHT;

        canvas_set_clip(x, y, clip_x1, clip_y1);
        for (int i = 0; i < text->section_count; i++) {
            text_section_t *section = &text->sections[i];
            int section_y = section->y - text->offset;
            if (section->paragraph->nchars > 0 && section_y < TEXT_VIEWER_CONTENT_HEIGHT && section_y + section->height > 0) {
                canvas_paragraph(section->paragraph, x, y + section_y, false);
            }
        }
        canvas_reset_clip();
    }

    ui_components_list_scrollbar_draw(text->current_line, text->lines, TEXT_VIEWER_LINES);

    ui_components_actions_bar_text_draw(
        STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "^%02X▲ ▼: Scroll^00\n"
        "B: Back",
        text->vertical_scroll_possible ? STL_DEFAULT : STL_GRAY
    );

    canvas_show();
}

/**
 * @brief Deinitialize the text viewer.
 */
static void deinit (void) {
    if (text) {
        for (int i = 0; i < text->section_count; i++) {
            rdpq_paragraph_free(text->sections[i].paragraph);
        }
        free(text->sections);
        free(text);
        text = NULL;
    }
}

/**
 * @brief Read the selected file.
 *
 * @param menu Pointer to the menu structure.
 * @param length Length of the file.
 * @return char* Contents without a terminator, or NULL after showing an error.
 */
static char *read_contents (menu_t *menu, size_t *length) {
    path_t *path = NULL;
    if (menu->browser.entry && menu->browser.entry->path) {
        path = path_create(menu->browser.entry->path);
    } else {
        path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
    }
    FILE *f = fopen(path_get(path), "r");
    path_free(path);
    if (f == NULL) {
        menu_show_error(menu, "This file can't be opened.\n\nCopy it to the SD card again.");
        return NULL;
    }

    char *contents = NULL;
    struct stat st;
    if (fstat(fileno(f), &st)) {
        menu_show_error(menu, "This file can't be read.\n\nCopy it to the SD card again.");
    } else if (st.st_size <= 0) {
        menu_show_error(menu, "This file is empty.");
    } else if (st.st_size > MAX_FILE_SIZE) {
        menu_show_error(menu, "This file is too long to show here.\n\nRead it on a PC.");
    } else if ((contents = malloc(st.st_size)) == NULL) {
        menu_show_error(menu, "There is not enough memory to show this file.\n\nRead it on a PC.");
    } else if (fread(contents, st.st_size, 1, f) != 1) {
        free(contents);
        contents = NULL;
        menu_show_error(menu, "This file can't be read.\n\nCopy it to the SD card again.");
    } else {
        *length = st.st_size;
    }
    fclose(f);
    return contents;
}

/**
 * @brief Initialize the text viewer.
 * 
 * @param menu Pointer to the menu structure.
 */
void view_text_viewer_init (menu_t *menu) {
    size_t length;
    char *contents = read_contents(menu, &length);
    if (!contents) {
        return;
    }

    if ((text = calloc(1, sizeof(text_file_t))) == NULL) {
        free(contents);
        return menu_show_error(menu, "There is not enough memory to show this file.\n\nRead it on a PC.");
    }

    rdpq_paragraph_builder_begin(&section_parms, FNT_DEFAULT, NULL);
    rdpq_paragraph_t *empty = rdpq_paragraph_builder_end();
    text->ascent = empty->advance_y;
    rdpq_paragraph_free(empty);

    const char *next = contents;
    const char *end = contents + length;
    while (next && next < end) {
        next = add_section(next, end);
        sound_poll_if_low();
    }
    free(contents);
    if (!next) {
        deinit();
        return menu_show_error(menu, "There is not enough memory to show this file.\n\nRead it on a PC.");
    }

    recalculate_scroll_state();
}

/**
 * @brief Display the text viewer.
 * 
 * @param menu Pointer to the menu structure.
 * @param display Pointer to the display surface.
 */
void view_text_viewer_display (menu_t *menu, surface_t *display) {
    process(menu);

    draw(menu, display);

    if (menu->next_mode != MENU_MODE_TEXT_VIEWER) {
        deinit();
    }
}
