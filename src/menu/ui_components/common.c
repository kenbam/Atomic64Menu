/**
 * @file common.c
 * @brief Common UI components implementation
 * @ingroup ui_components
 */

#include <stdarg.h>
#include <time.h>

#include "../ui_components.h"
#include "../fonts.h"
#include "../look.h"
#include "../time_text.h"
#include "../ui_clock.h"
#include "constants.h"
#include "utils/utils.h"

#define NOTE_TICKS  (10 * UI_CLOCK_RATE)

static bool text_panel_enabled = true;
static uint8_t text_panel_alpha = 112;

static const ui_theme_palette_t ui_theme_palettes[] = {
    {
        .border = BORDER_COLOR,
        .progress_done = PROGRESSBAR_DONE_COLOR,
        .progress_bg = PROGRESSBAR_BG_COLOR,
        .scrollbar_bg = SCROLLBAR_BG_COLOR,
        .scrollbar_inactive = SCROLLBAR_INACTIVE_COLOR,
        .scrollbar_position = SCROLLBAR_POSITION_COLOR,
        .dialog_bg = DIALOG_BG_COLOR,
        .file_list_highlight = FILE_LIST_HIGHLIGHT_COLOR,
        .context_menu_highlight = CONTEXT_MENU_HIGHLIGHT_COLOR,
        .tab_inactive_border = TAB_INACTIVE_BORDER_COLOR,
        .tab_active_border = TAB_ACTIVE_BORDER_COLOR,
        .tab_inactive_bg = TAB_INACTIVE_BACKGROUND_COLOR,
        .tab_active_bg = TAB_ACTIVE_BACKGROUND_COLOR,
    },
    {
        // Solarized Dark-inspired palette
        .border = RGBA32(0x93, 0xA1, 0xA1, 0xFF),
        .progress_done = RGBA32(0x2A, 0xA1, 0x98, 0xFF),
        .progress_bg = RGBA32(0x00, 0x2B, 0x36, 0xFF),
        .scrollbar_bg = RGBA32(0x07, 0x36, 0x42, 0xFF),
        .scrollbar_inactive = RGBA32(0x58, 0x6E, 0x75, 0xFF),
        .scrollbar_position = RGBA32(0x26, 0x8B, 0xD2, 0xFF),
        .dialog_bg = RGBA32(0x00, 0x2B, 0x36, 0xFF),
        .file_list_highlight = RGBA32(0x07, 0x36, 0x42, 0xFF),
        .context_menu_highlight = RGBA32(0x07, 0x36, 0x42, 0xFF),
        .tab_inactive_border = RGBA32(0x58, 0x6E, 0x75, 0xFF),
        .tab_active_border = RGBA32(0x93, 0xA1, 0xA1, 0xFF),
        .tab_inactive_bg = RGBA32(0x00, 0x2B, 0x36, 0xFF),
        .tab_active_bg = RGBA32(0x07, 0x36, 0x42, 0xFF),
    },
    {
        // Gruvbox dark-inspired palette
        .border = RGBA32(0xD5, 0xC4, 0xA1, 0xFF),
        .progress_done = RGBA32(0x98, 0x97, 0x1A, 0xFF),
        .progress_bg = RGBA32(0x28, 0x28, 0x28, 0xFF),
        .scrollbar_bg = RGBA32(0x3C, 0x38, 0x36, 0xFF),
        .scrollbar_inactive = RGBA32(0x50, 0x49, 0x45, 0xFF),
        .scrollbar_position = RGBA32(0xD7, 0x99, 0x21, 0xFF),
        .dialog_bg = RGBA32(0x1D, 0x20, 0x21, 0xFF),
        .file_list_highlight = RGBA32(0x45, 0x3B, 0x2C, 0xFF),
        .context_menu_highlight = RGBA32(0x45, 0x3B, 0x2C, 0xFF),
        .tab_inactive_border = RGBA32(0x66, 0x5C, 0x54, 0xFF),
        .tab_active_border = RGBA32(0xD5, 0xC4, 0xA1, 0xFF),
        .tab_inactive_bg = RGBA32(0x3C, 0x38, 0x36, 0xFF),
        .tab_active_bg = RGBA32(0x50, 0x49, 0x45, 0xFF),
    },
    {
        // CRT terminal-inspired green palette
        .border = RGBA32(0x9C, 0xFF, 0x9C, 0xFF),
        .progress_done = RGBA32(0x4D, 0xFF, 0x66, 0xFF),
        .progress_bg = RGBA32(0x00, 0x10, 0x00, 0xFF),
        .scrollbar_bg = RGBA32(0x00, 0x18, 0x00, 0xFF),
        .scrollbar_inactive = RGBA32(0x00, 0x26, 0x00, 0xFF),
        .scrollbar_position = RGBA32(0x57, 0xFF, 0x57, 0xFF),
        .dialog_bg = RGBA32(0x00, 0x08, 0x00, 0xFF),
        .file_list_highlight = RGBA32(0x00, 0x22, 0x00, 0xFF),
        .context_menu_highlight = RGBA32(0x00, 0x22, 0x00, 0xFF),
        .tab_inactive_border = RGBA32(0x33, 0x88, 0x33, 0xFF),
        .tab_active_border = RGBA32(0x9C, 0xFF, 0x9C, 0xFF),
        .tab_inactive_bg = RGBA32(0x00, 0x14, 0x00, 0xFF),
        .tab_active_bg = RGBA32(0x00, 0x2A, 0x00, 0xFF),
    },
    {
        // Retrowave-inspired neon palette
        .border = RGBA32(0xFF, 0x6B, 0xC8, 0xFF),
        .progress_done = RGBA32(0x00, 0xE5, 0xFF, 0xFF),
        .progress_bg = RGBA32(0x16, 0x08, 0x24, 0xFF),
        .scrollbar_bg = RGBA32(0x23, 0x10, 0x38, 0xFF),
        .scrollbar_inactive = RGBA32(0x2E, 0x18, 0x4A, 0xFF),
        .scrollbar_position = RGBA32(0xFF, 0x9D, 0x00, 0xFF),
        .dialog_bg = RGBA32(0x0F, 0x05, 0x19, 0xFF),
        .file_list_highlight = RGBA32(0x31, 0x16, 0x4E, 0xFF),
        .context_menu_highlight = RGBA32(0x31, 0x16, 0x4E, 0xFF),
        .tab_inactive_border = RGBA32(0x77, 0x32, 0xA6, 0xFF),
        .tab_active_border = RGBA32(0xFF, 0x6B, 0xC8, 0xFF),
        .tab_inactive_bg = RGBA32(0x23, 0x10, 0x38, 0xFF),
        .tab_active_bg = RGBA32(0x42, 0x1D, 0x66, 0xFF),
    },
    {
        // Nord-inspired cool palette
        .border = RGBA32(0xD8, 0xDE, 0xE9, 0xFF),
        .progress_done = RGBA32(0x88, 0xC0, 0xD0, 0xFF),
        .progress_bg = RGBA32(0x2E, 0x34, 0x40, 0xFF),
        .scrollbar_bg = RGBA32(0x3B, 0x42, 0x52, 0xFF),
        .scrollbar_inactive = RGBA32(0x43, 0x4C, 0x5E, 0xFF),
        .scrollbar_position = RGBA32(0x81, 0xA1, 0xC1, 0xFF),
        .dialog_bg = RGBA32(0x2E, 0x34, 0x40, 0xFF),
        .file_list_highlight = RGBA32(0x3B, 0x42, 0x52, 0xFF),
        .context_menu_highlight = RGBA32(0x3B, 0x42, 0x52, 0xFF),
        .tab_inactive_border = RGBA32(0x4C, 0x56, 0x6A, 0xFF),
        .tab_active_border = RGBA32(0xD8, 0xDE, 0xE9, 0xFF),
        .tab_inactive_bg = RGBA32(0x2E, 0x34, 0x40, 0xFF),
        .tab_active_bg = RGBA32(0x43, 0x4C, 0x5E, 0xFF),
    },
    {
        // Dracula-inspired palette
        .border = RGBA32(0xF8, 0xF8, 0xF2, 0xFF),
        .progress_done = RGBA32(0x50, 0xFA, 0x7B, 0xFF),
        .progress_bg = RGBA32(0x28, 0x2A, 0x36, 0xFF),
        .scrollbar_bg = RGBA32(0x44, 0x47, 0x5A, 0xFF),
        .scrollbar_inactive = RGBA32(0x38, 0x3A, 0x4A, 0xFF),
        .scrollbar_position = RGBA32(0xBD, 0x93, 0xF9, 0xFF),
        .dialog_bg = RGBA32(0x1E, 0x1F, 0x29, 0xFF),
        .file_list_highlight = RGBA32(0x36, 0x38, 0x46, 0xFF),
        .context_menu_highlight = RGBA32(0x36, 0x38, 0x46, 0xFF),
        .tab_inactive_border = RGBA32(0x62, 0x72, 0xA4, 0xFF),
        .tab_active_border = RGBA32(0xFF, 0x79, 0xC6, 0xFF),
        .tab_inactive_bg = RGBA32(0x28, 0x2A, 0x36, 0xFF),
        .tab_active_bg = RGBA32(0x36, 0x38, 0x46, 0xFF),
    },
    {
        // Amber terminal-inspired palette
        .border = RGBA32(0xFF, 0xD0, 0x7A, 0xFF),
        .progress_done = RGBA32(0xFF, 0xB0, 0x2E, 0xFF),
        .progress_bg = RGBA32(0x12, 0x0A, 0x00, 0xFF),
        .scrollbar_bg = RGBA32(0x1B, 0x10, 0x00, 0xFF),
        .scrollbar_inactive = RGBA32(0x26, 0x17, 0x00, 0xFF),
        .scrollbar_position = RGBA32(0xFF, 0xC0, 0x4C, 0xFF),
        .dialog_bg = RGBA32(0x0D, 0x07, 0x00, 0xFF),
        .file_list_highlight = RGBA32(0x2C, 0x1A, 0x00, 0xFF),
        .context_menu_highlight = RGBA32(0x2C, 0x1A, 0x00, 0xFF),
        .tab_inactive_border = RGBA32(0x99, 0x66, 0x22, 0xFF),
        .tab_active_border = RGBA32(0xFF, 0xD0, 0x7A, 0xFF),
        .tab_inactive_bg = RGBA32(0x1B, 0x10, 0x00, 0xFF),
        .tab_active_bg = RGBA32(0x33, 0x1E, 0x00, 0xFF),
    },
    {
        // Ocean teal / arcade cabinet palette
        .border = RGBA32(0xD2, 0xFF, 0xF3, 0xFF),
        .progress_done = RGBA32(0x00, 0xD5, 0xB8, 0xFF),
        .progress_bg = RGBA32(0x05, 0x1A, 0x1E, 0xFF),
        .scrollbar_bg = RGBA32(0x0A, 0x24, 0x29, 0xFF),
        .scrollbar_inactive = RGBA32(0x0F, 0x31, 0x38, 0xFF),
        .scrollbar_position = RGBA32(0x4D, 0xF5, 0xD0, 0xFF),
        .dialog_bg = RGBA32(0x03, 0x12, 0x15, 0xFF),
        .file_list_highlight = RGBA32(0x0C, 0x2E, 0x34, 0xFF),
        .context_menu_highlight = RGBA32(0x0C, 0x2E, 0x34, 0xFF),
        .tab_inactive_border = RGBA32(0x1D, 0x66, 0x70, 0xFF),
        .tab_active_border = RGBA32(0x7A, 0xFF, 0xE3, 0xFF),
        .tab_inactive_bg = RGBA32(0x08, 0x21, 0x25, 0xFF),
        .tab_active_bg = RGBA32(0x0F, 0x38, 0x40, 0xFF),
    },
    {
        // Monokai-inspired palette
        .border = RGBA32(0xF8, 0xF8, 0xF2, 0xFF),
        .progress_done = RGBA32(0xA6, 0xE2, 0x2E, 0xFF),
        .progress_bg = RGBA32(0x27, 0x28, 0x22, 0xFF),
        .scrollbar_bg = RGBA32(0x3E, 0x3D, 0x32, 0xFF),
        .scrollbar_inactive = RGBA32(0x49, 0x48, 0x3E, 0xFF),
        .scrollbar_position = RGBA32(0x66, 0xD9, 0xEF, 0xFF),
        .dialog_bg = RGBA32(0x1E, 0x1F, 0x1C, 0xFF),
        .file_list_highlight = RGBA32(0x3A, 0x3B, 0x34, 0xFF),
        .context_menu_highlight = RGBA32(0x3A, 0x3B, 0x34, 0xFF),
        .tab_inactive_border = RGBA32(0x75, 0x71, 0x5E, 0xFF),
        .tab_active_border = RGBA32(0xFD, 0x97, 0x1F, 0xFF),
        .tab_inactive_bg = RGBA32(0x2B, 0x2C, 0x27, 0xFF),
        .tab_active_bg = RGBA32(0x3A, 0x3B, 0x34, 0xFF),
    },
    {
        // One Dark-inspired palette
        .border = RGBA32(0xAB, 0xB2, 0xBF, 0xFF),
        .progress_done = RGBA32(0x98, 0xC3, 0x79, 0xFF),
        .progress_bg = RGBA32(0x28, 0x2C, 0x34, 0xFF),
        .scrollbar_bg = RGBA32(0x21, 0x25, 0x2B, 0xFF),
        .scrollbar_inactive = RGBA32(0x2F, 0x34, 0x3D, 0xFF),
        .scrollbar_position = RGBA32(0x61, 0xAF, 0xEF, 0xFF),
        .dialog_bg = RGBA32(0x1E, 0x22, 0x28, 0xFF),
        .file_list_highlight = RGBA32(0x31, 0x36, 0x3F, 0xFF),
        .context_menu_highlight = RGBA32(0x31, 0x36, 0x3F, 0xFF),
        .tab_inactive_border = RGBA32(0x4B, 0x52, 0x5F, 0xFF),
        .tab_active_border = RGBA32(0x61, 0xAF, 0xEF, 0xFF),
        .tab_inactive_bg = RGBA32(0x21, 0x25, 0x2B, 0xFF),
        .tab_active_bg = RGBA32(0x31, 0x36, 0x3F, 0xFF),
    },
    {
        // Tokyo Night-inspired palette
        .border = RGBA32(0xC0, 0xCA, 0xF5, 0xFF),
        .progress_done = RGBA32(0x73, 0xD0, 0xFF, 0xFF),
        .progress_bg = RGBA32(0x1A, 0x1B, 0x26, 0xFF),
        .scrollbar_bg = RGBA32(0x1F, 0x23, 0x35, 0xFF),
        .scrollbar_inactive = RGBA32(0x29, 0x2E, 0x42, 0xFF),
        .scrollbar_position = RGBA32(0x7A, 0xA2, 0xF7, 0xFF),
        .dialog_bg = RGBA32(0x14, 0x16, 0x1F, 0xFF),
        .file_list_highlight = RGBA32(0x24, 0x27, 0x3A, 0xFF),
        .context_menu_highlight = RGBA32(0x24, 0x27, 0x3A, 0xFF),
        .tab_inactive_border = RGBA32(0x41, 0x4A, 0x6E, 0xFF),
        .tab_active_border = RGBA32(0xBB, 0x9A, 0xF7, 0xFF),
        .tab_inactive_bg = RGBA32(0x1A, 0x1D, 0x2D, 0xFF),
        .tab_active_bg = RGBA32(0x26, 0x2A, 0x40, 0xFF),
    },
    {
        // Catppuccin Mocha-inspired palette
        .border = RGBA32(0xCD, 0xD6, 0xF4, 0xFF),
        .progress_done = RGBA32(0xA6, 0xE3, 0xA1, 0xFF),
        .progress_bg = RGBA32(0x1E, 0x1E, 0x2E, 0xFF),
        .scrollbar_bg = RGBA32(0x31, 0x32, 0x44, 0xFF),
        .scrollbar_inactive = RGBA32(0x45, 0x47, 0x5A, 0xFF),
        .scrollbar_position = RGBA32(0x89, 0xB4, 0xFA, 0xFF),
        .dialog_bg = RGBA32(0x18, 0x18, 0x25, 0xFF),
        .file_list_highlight = RGBA32(0x30, 0x32, 0x47, 0xFF),
        .context_menu_highlight = RGBA32(0x30, 0x32, 0x47, 0xFF),
        .tab_inactive_border = RGBA32(0x58, 0x5B, 0x70, 0xFF),
        .tab_active_border = RGBA32(0xF5, 0xC2, 0xE7, 0xFF),
        .tab_inactive_bg = RGBA32(0x24, 0x25, 0x35, 0xFF),
        .tab_active_bg = RGBA32(0x30, 0x32, 0x47, 0xFF),
    },
};

static const char *ui_theme_names[] = {
    "Classic",
    "Solarized",
    "Gruvbox",
    "CRT Green",
    "Retrowave",
    "Nord",
    "Dracula",
    "Amber Terminal",
    "Ocean Teal",
    "Monokai",
    "One Dark",
    "Tokyo Night",
    "Catppuccin",
};

static int active_theme_id = 0;
static ui_theme_palette_t active_theme = {
    .border = BORDER_COLOR,
    .progress_done = PROGRESSBAR_DONE_COLOR,
    .progress_bg = PROGRESSBAR_BG_COLOR,
    .scrollbar_bg = SCROLLBAR_BG_COLOR,
    .scrollbar_inactive = SCROLLBAR_INACTIVE_COLOR,
    .scrollbar_position = SCROLLBAR_POSITION_COLOR,
    .dialog_bg = DIALOG_BG_COLOR,
    .file_list_highlight = FILE_LIST_HIGHLIGHT_COLOR,
    .context_menu_highlight = CONTEXT_MENU_HIGHLIGHT_COLOR,
    .tab_inactive_border = TAB_INACTIVE_BORDER_COLOR,
    .tab_active_border = TAB_ACTIVE_BORDER_COLOR,
    .tab_inactive_bg = TAB_INACTIVE_BACKGROUND_COLOR,
    .tab_active_bg = TAB_ACTIVE_BACKGROUND_COLOR,
};

void ui_components_set_theme(int theme_id) {
    int max_theme = (int)(sizeof(ui_theme_palettes) / sizeof(ui_theme_palettes[0])) - 1;
    assertf(ui_components_theme_count() == fonts_theme_count(),
            "Theme count mismatch: UI has %d, fonts has %d",
            ui_components_theme_count(), fonts_theme_count());
    if (theme_id < 0 || theme_id > max_theme) {
        theme_id = 0;
    }
    active_theme_id = theme_id;
    if (look_is_active()) {
        return;     // It has its own colors, also in a playlist with a theme.
    }
    active_theme = ui_theme_palettes[theme_id];
    fonts_set_theme(theme_id);
    canvas_forget();
}

void ui_components_set_palette(const ui_theme_palette_t *palette) {
    active_theme = *palette;        // The canvas sees new colors by itself
}

int ui_components_get_theme(void) {
    return active_theme_id;
}

const char *ui_components_theme_name(int theme_id) {
    int max_theme = (int)(sizeof(ui_theme_names) / sizeof(ui_theme_names[0])) - 1;
    if (theme_id < 0 || theme_id > max_theme) {
        return ui_theme_names[0];
    }
    return ui_theme_names[theme_id];
}

int ui_components_theme_count(void) {
    return (int)(sizeof(ui_theme_names) / sizeof(ui_theme_names[0]));
}

color_t ui_components_get_highlight_color(void) {
    return active_theme.file_list_highlight;
}

color_t ui_components_file_list_highlight_color(void) {
    return active_theme.file_list_highlight;
}

color_t ui_components_get_progress_color(void) {
    return active_theme.progress_done;
}

void ui_components_selected_row_draw(int x0, int y0, int x1, int y1) {
    if (look_has_selection()) {
        look_draw_selection((area_t) { x0, y0, x1, y1 });
    } else {
        ui_components_box_draw(x0, y0, x1, y1, active_theme.file_list_highlight);
    }
}

menu_font_style_t ui_components_selected_row_style(menu_font_style_t style) {
    return look_has_selection() ? (menu_font_style_t)look_dialog_selected_style() : style;
}

color_t ui_components_list_bar_color(bool selected) {
    if (look_is_active() && selected) {
        return active_theme.file_list_highlight;
    }
    // Dark enough for white text.
    color_t color = active_theme.progress_done;
    int part = selected ? 3 : 2;
    return RGBA32(color.r * part / 6, color.g * part / 6, color.b * part / 6, 0xFF);
}

color_t ui_components_context_menu_highlight_color(void) {
    return active_theme.context_menu_highlight;
}

/**
 * @brief Draw a box with the specified color.
 * 
 * @param x0 The x-coordinate of the top-left corner.
 * @param y0 The y-coordinate of the top-left corner.
 * @param x1 The x-coordinate of the bottom-right corner.
 * @param y1 The y-coordinate of the bottom-right corner.
 * @param color The color of the box.
 */
void ui_components_box_draw (int x0, int y0, int x1, int y1, color_t color) {
    canvas_fill(x0, y0, x1, y1, color);
}

/**
 * @brief Draw a border with the specified color.
 * 
 * @param x0 The x-coordinate of the top-left corner.
 * @param y0 The y-coordinate of the top-left corner.
 * @param x1 The x-coordinate of the bottom-right corner.
 * @param y1 The y-coordinate of the bottom-right corner.
 * @param color The color of the border.
 */
static void ui_components_border_draw_internal (int x0, int y0, int x1, int y1, color_t color) {
    canvas_fill(x0 - BORDER_THICKNESS, y0 - BORDER_THICKNESS, x1 + BORDER_THICKNESS, y0, color);
    canvas_fill(x0 - BORDER_THICKNESS, y1, x1 + BORDER_THICKNESS, y1 + BORDER_THICKNESS, color);
    canvas_fill(x0 - BORDER_THICKNESS, y0, x0, y1, color);
    canvas_fill(x1, y0, x1 + BORDER_THICKNESS, y1, color);
}

static void ui_components_text_panel_draw (int y0) {
    if (!text_panel_enabled || text_panel_alpha == 0) {
        return;
    }

    int x0 = VISIBLE_AREA_X0;
    int x1 = VISIBLE_AREA_X1;
    int y1 = LAYOUT_ACTIONS_SEPARATOR_Y + BORDER_THICKNESS;
    if (y0 >= y1) {
        return;
    }

    if (!ui_components_background_darken(x0, y0, x1, y1, text_panel_alpha)) {
        canvas_blend(x0, y0, x1, y1, RGBA32(0x00, 0x00, 0x00, text_panel_alpha));
    }
}

void ui_components_set_text_panel (bool enabled, uint8_t alpha) {
    text_panel_enabled = enabled;
    text_panel_alpha = alpha;
}

/**
 * @brief Draw a border with the default border color.
 * 
 * @param x0 The x-coordinate of the top-left corner.
 * @param y0 The y-coordinate of the top-left corner.
 * @param x1 The x-coordinate of the bottom-right corner.
 * @param y1 The y-coordinate of the bottom-right corner.
 */
void ui_components_border_draw (int x0, int y0, int x1, int y1) {
    ui_components_border_draw_internal(x0, y0, x1, y1, active_theme.border);
}

/**
 * @brief Draw the layout with tabs.
 */
static int second_line_chars[2];    // Of the actions bar, on the left and on the right. The clock is between them.

void ui_components_layout_draw_tabbed (void) {
    if (look_is_active()) {
        look_draw_frame(true);
        return;
    }
    second_line_chars[0] = second_line_chars[1] = 0;
    ui_components_text_panel_draw(VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS);

    ui_components_border_draw(
        VISIBLE_AREA_X0,
        VISIBLE_AREA_Y0 + TAB_HEIGHT + BORDER_THICKNESS,
        VISIBLE_AREA_X1,
        VISIBLE_AREA_Y1
    );

    ui_components_box_draw(
        VISIBLE_AREA_X0,
        LAYOUT_ACTIONS_SEPARATOR_Y,
        VISIBLE_AREA_X1,
        LAYOUT_ACTIONS_SEPARATOR_Y + BORDER_THICKNESS,
        active_theme.border
    );
    if (!ui_components_background_is_animated()) {
        canvas_end_background(false);
    }
}

/**
 * @brief Draw the layout.
 */
void ui_components_layout_draw (void) {
    if (look_is_active()) {
        look_draw_frame(false);
        return;
    }
    second_line_chars[0] = second_line_chars[1] = 0;
    ui_components_text_panel_draw(VISIBLE_AREA_Y0 + BORDER_THICKNESS);

    ui_components_border_draw(
        VISIBLE_AREA_X0,
        VISIBLE_AREA_Y0,
        VISIBLE_AREA_X1,
        VISIBLE_AREA_Y1
    );
    ui_components_box_draw(
        VISIBLE_AREA_X0,
        LAYOUT_ACTIONS_SEPARATOR_Y,
        VISIBLE_AREA_X1,
        LAYOUT_ACTIONS_SEPARATOR_Y + BORDER_THICKNESS,
        active_theme.border
    );
    if (!ui_components_background_is_animated()) {
        canvas_end_background(false);
    }
}

/**
 * @brief Draw a progress bar.
 * 
 * @param x0 The x-coordinate of the top-left corner.
 * @param y0 The y-coordinate of the top-left corner.
 * @param x1 The x-coordinate of the bottom-right corner.
 * @param y1 The y-coordinate of the bottom-right corner.
 * @param progress The progress value (0.0 to 1.0).
 */
void ui_components_progressbar_draw (int x0, int y0, int x1, int y1, float progress) {    
    float progress_width = progress * (x1 - x0);

    ui_components_box_draw(x0, y0, x0 + progress_width, y1, active_theme.progress_done);
    ui_components_box_draw(x0 + progress_width, y0, x1, y1, active_theme.progress_bg);
}

/**
 * @brief Draw a seek bar.
 * 
 * @param position The position value (0.0 to 1.0).
 */
void ui_components_seekbar_draw (float position) {
    int x0 = SEEKBAR_X;
    int y0 = SEEKBAR_Y;
    int x1 = SEEKBAR_X + SEEKBAR_WIDTH;
    int y1 = SEEKBAR_Y + SEEKBAR_HEIGHT;

    ui_components_border_draw(x0, y0, x1, y1);
    ui_components_progressbar_draw(x0, y0, x1, y1, position);
}

/**
 * @brief Draw a loader.
 * 
 * @param progress The progress value (0.0 to 1.0).
 * @param msg The message to display truncated to 30 characters.
 */
void ui_components_loader_draw (float progress, const char *msg) {
    int x0 = LOADER_X;
    int y0 = LOADER_Y;
    int x1 = LOADER_X + LOADER_WIDTH;
    int y1 = LOADER_Y + LOADER_HEIGHT;

    if (look_is_active()) {
        ui_components_dialog_draw(LOADER_WIDTH + 60, 124);
    }
    ui_components_border_draw(x0, y0, x1, y1);
    ui_components_progressbar_draw(x0, y0, x1, y1, progress);

    if (msg != NULL) {
        ui_components_main_text_draw(
            STL_DEFAULT,
            ALIGN_CENTER, VALIGN_CENTER,
            "\n%.30s",
            msg
        );
    }
}

/**
 * @brief Draw a scrollbar.
 * 
 * @param x The x-coordinate of the top-left corner.
 * @param y The y-coordinate of the top-left corner.
 * @param width The width of the scrollbar.
 * @param height The height of the scrollbar.
 * @param position The current position.
 * @param items The total number of items.
 * @param visible_items The number of visible items.
 */
void ui_components_scrollbar_draw (int x, int y, int width, int height, int position, int items, int visible_items) {
    if (items <= 1 || items <= visible_items) {
        ui_components_box_draw(x, y, x + width, y + height, active_theme.scrollbar_inactive);
    } else {
        int scroll_height = (int) ((visible_items / (float) (items)) * height);
        float scroll_position = ((position / (float) (items - 1)) * (height - scroll_height));

        if (look_draw_scrollbar((area_t) { x, y, x + width, y + height }, (area_t) { x, y + scroll_position, x + width, y + scroll_position + scroll_height })) {
            return;
        }
        ui_components_box_draw(x, y, x + width, y + height, active_theme.scrollbar_bg);
        ui_components_box_draw(x, y + scroll_position, x + width, y + scroll_position + scroll_height, active_theme.scrollbar_position);
    }
}

/**
 * @brief Draw a list scrollbar.
 * 
 * @param position The current position.
 * @param items The total number of items.
 * @param visible_items The number of visible items.
 */
void ui_components_list_scrollbar_draw (int position, int items, int visible_items) {
    ui_components_scrollbar_draw(
        LIST_SCROLLBAR_X,
        LIST_SCROLLBAR_Y,
        LIST_SCROLLBAR_WIDTH,
        LIST_SCROLLBAR_HEIGHT,
        position,
        items,
        visible_items
    );
}

/**
 * @brief Draw a dialog box.
 * 
 * @param width The width of the dialog box.
 * @param height The height of the dialog box.
 */
void ui_components_dialog_draw (int width, int height) {
    int x0 = DISPLAY_CENTER_X - (width / 2);
    int y0 = DISPLAY_CENTER_Y - (height / 2);
    int x1 = DISPLAY_CENTER_X + (width / 2);
    int y1 = DISPLAY_CENTER_Y + (height / 2);

    if (look_is_active()) {
        look_draw_dialog((area_t) { x0, y0, x1, y1 });
        return;
    }
    ui_components_border_draw(x0, y0, x1, y1);
    ui_components_box_draw(x0, y0, x1, y1, active_theme.dialog_bg);
}

static int hex_digit (char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// rdpq_text asserts on "$" or "^" without a valid font or style id, and file names can contain both.
char *ui_components_text_escape (const char *text) {
    if (!text[strcspn(text, "$^")]) {
        return NULL;
    }
    char *escaped = malloc((strlen(text) * 2) + 1);
    if (!escaped) {
        return NULL;
    }
    char *out = escaped;
    for (const char *in = text; *in; in++) {
        bool is_style = in[0] == '^' && in[1] == '0' && hex_digit(in[2]) >= 0 && hex_digit(in[2]) <= STL_GRAY;
        if (*in == '$' || (*in == '^' && !is_style)) {
            *out++ = *in;
        }
        *out++ = *in;
    }
    *out = '\0';
    return escaped;
}

static char *format_text (char *buffer, size_t size, int *nbytes, const char *fmt, va_list va) {
    size_t length = size;
    char *formatted = vasnprintf(buffer, &length, fmt, va);
    if (!formatted) {
        buffer[0] = '\0';
        formatted = buffer;
    }
    char *escaped = ui_components_text_escape(formatted);
    if (escaped) {
        if (formatted != buffer) {
            free(formatted);
        }
        formatted = escaped;
    }
    *nbytes = strlen(formatted);
    return formatted;
}

/**
 * @brief Draw a message box with formatted text.
 * 
 * @param fmt The format string.
 * @param ... The format arguments.
 */
/** Where the lines with the controls start, "A: Delete   B: Cancel". They are at the end. */
static char *find_controls (char *text) {
    char *found = NULL;
    for (char *line = text; line; line = strchr(line, '\n')) {
        line += *line == '\n';
        bool is_control = line[0] && strchr("ABRLZ", line[0]) && line[1] == ':' && line[2] == ' ';
        found = is_control ? (found ? found : line) : line[0] && line[0] != '\n' ? NULL : found;
    }
    return found;
}

void ui_components_messagebox_draw (char *fmt, ...) {
    char buffer[512];
    int nbytes;

    va_list va;
    va_start(va, fmt);
    char *formatted = format_text(buffer, sizeof(buffer), &nbytes, fmt, va);
    va_end(va);

    char controls[64] = "";
    char *found = look_is_active() ? find_controls(formatted) : NULL;
    if (found && strlen(found) < sizeof(controls)) {
        strcpy(controls, found);
        while (found > formatted && found[-1] == '\n') {
            found--;
        }
        *found = '\0';
        nbytes = found - formatted;
    }
    int more = controls[0] ? LOOK_KEYS_HEIGHT + 14 : 0;

    look_begin_dialog();
    rdpq_paragraph_t *paragraph = fonts_build(&(rdpq_textparms_t) {
        .width = MESSAGEBOX_MAX_WIDTH,
        .height = VISIBLE_AREA_HEIGHT,
        .align = ALIGN_CENTER,
        .valign = VALIGN_CENTER,
        .wrap = WRAP_WORD,
        .line_spacing = TEXT_LINE_SPACING_ADJUST,
        .disable_aa_fix = true,
    }, formatted, nbytes);

    if (formatted != buffer) {
        free(formatted);
    }

    int width = paragraph->bbox.x1 - paragraph->bbox.x0, height = paragraph->bbox.y1 - paragraph->bbox.y0 + more;
    if (more) {
        width = MAX(width, look_draw_keys(controls, 0, 0, 0, true));
    }
    ui_components_dialog_draw(width + MESSAGEBOX_MARGIN, height + MESSAGEBOX_MARGIN);

    canvas_paragraph(paragraph, DISPLAY_CENTER_X - (MESSAGEBOX_MAX_WIDTH / 2), VISIBLE_AREA_Y0 - (more / 2), true);
    if (more) {
        look_draw_keys(controls, 0, DISPLAY_CENTER_Y + (height / 2) - LOOK_KEYS_HEIGHT, DISPLAY_WIDTH, false);
    }
}

void ui_components_messagebox_show (char *text) {
    surface_t *display = display_get();
    canvas_begin(display);
    ui_components_background_draw();
    ui_components_messagebox_draw("%s", text);
    canvas_show();
}

ui_region_t ui_components_content_region_get(bool tabbed, int top_padding, int bottom_padding) {
    int x = VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL;
    int y = VISIBLE_AREA_Y0 + TEXT_MARGIN_VERTICAL + TEXT_OFFSET_VERTICAL;
    int height = LAYOUT_ACTIONS_SEPARATOR_Y - OVERSCAN_HEIGHT - (TEXT_MARGIN_VERTICAL * 2);

    if (tabbed) {
        y += TAB_HEIGHT + BORDER_THICKNESS;
        height -= TAB_HEIGHT + BORDER_THICKNESS;
    }

    y += top_padding;
    height -= top_padding + bottom_padding;
    if (height < 0) {
        height = 0;
    }

    return (ui_region_t) {
        .x = x,
        .y = y,
        .width = VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2),
        .height = height,
    };
}

void ui_components_text_draw_in_region (const ui_region_t *region, menu_font_style_t style, char *fmt, ...) {
    if (!region || region->width <= 0 || region->height <= 0) {
        return;
    }

    char buffer[2048];
    int nbytes;

    va_list va;
    va_start(va, fmt);
    char *formatted = format_text(buffer, sizeof(buffer), &nbytes, fmt, va);
    va_end(va);

    canvas_text(
        &(rdpq_textparms_t) {
            .style_id = style,
            .width = region->width,
            .height = region->height,
            .align = ALIGN_LEFT,
            .valign = VALIGN_TOP,
            .wrap = WRAP_WORD,
            .line_spacing = TEXT_LINE_SPACING_ADJUST,
            .disable_aa_fix = true,
        },
        region->x,
        region->y,
        formatted,
        nbytes
    );

    if (formatted != buffer) {
        free(formatted);
    }
}

/**
 * @brief Draw the main text with formatted content.
 * 
 * @param style The font style.
 * @param align The horizontal alignment.
 * @param valign The vertical alignment.
 * @param fmt The format string.
 * @param ... The format arguments.
 */
void ui_components_main_text_draw (menu_font_style_t style, rdpq_align_t align, rdpq_valign_t valign, char *fmt, ...) {
    char buffer[1024];
    int nbytes;

    va_list va;
    va_start(va, fmt);
    char *formatted = format_text(buffer, sizeof(buffer), &nbytes, fmt, va);
    va_end(va);

    canvas_text(
        &(rdpq_textparms_t) {
            .style_id = style,
            .width = VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2),
            .height = LAYOUT_ACTIONS_SEPARATOR_Y - OVERSCAN_HEIGHT - (TEXT_MARGIN_VERTICAL * 2),
            .align = align,
            .valign = valign,
            .wrap = WRAP_WORD,
            .line_spacing = TEXT_LINE_SPACING_ADJUST,
            .disable_aa_fix = true,
        },
        VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL,
        VISIBLE_AREA_Y0 + TEXT_MARGIN_VERTICAL + TEXT_OFFSET_VERTICAL,
        formatted,
        nbytes
    );

    if (formatted != buffer) {
        free(formatted);
    }
}

/** @brief Draw the title of a screen on one line. A name that is too long ends with "…". */
void ui_components_title_draw (const char *text) {
    if (look_is_active()) {
        look_draw_title(text);
        return;
    }
    canvas_line(
        STL_YELLOW, ALIGN_CENTER,
        VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL, VISIBLE_AREA_Y0 + TEXT_MARGIN_VERTICAL + TEXT_OFFSET_VERTICAL,
        VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2), text, NULL
    );
}

static int count_second_line_chars (const char *text) {
    const char *line = strchr(text, '\n');
    int count = 0;
    for (const char *c = line ? line + 1 : ""; *c && *c != '\n'; c++) {
        if (*c == '^' && c[1] && c[2]) {
            c += 2;     // A change of style
        } else if ((*c & 0xC0) != 0x80) {
            count++;
        }
    }
    return count;
}

/**
 * @brief Draw the actions bar text with formatted content.
 * 
 * @param style The font style.
 * @param align The horizontal alignment.
 * @param valign The vertical alignment.
 * @param fmt The format string.
 * @param ... The format arguments.
 */
void ui_components_actions_bar_text_draw (menu_font_style_t style, rdpq_align_t align, rdpq_valign_t valign, char *fmt, ...) {
    char buffer[256];
    int nbytes;

    va_list va;
    va_start(va, fmt);
    char *formatted = format_text(buffer, sizeof(buffer), &nbytes, fmt, va);
    va_end(va);

    if (look_is_active()) {
        look_draw_actions(formatted);
        if (formatted != buffer) {
            free(formatted);
        }
        return;
    }
    if (align != ALIGN_CENTER) {
        second_line_chars[align == ALIGN_RIGHT] = count_second_line_chars(formatted);
    }
    canvas_text(
        &(rdpq_textparms_t) {
            .style_id = style,
            .width = VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2),
            .height = VISIBLE_AREA_Y1 - LAYOUT_ACTIONS_SEPARATOR_Y - BORDER_THICKNESS - (TEXT_MARGIN_VERTICAL * 2),
            .align = align,
            .valign = valign,
            .wrap = WRAP_ELLIPSES,
            .line_spacing = TEXT_LINE_SPACING_ADJUST,
            .disable_aa_fix = true,
        },
        VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL,
        LAYOUT_ACTIONS_SEPARATOR_Y + BORDER_THICKNESS + TEXT_MARGIN_VERTICAL + TEXT_OFFSET_VERTICAL,
        formatted,
        nbytes
    );

    if (formatted != buffer) {
        free(formatted);
    }
}

static char note[32];
static uint32_t note_until;
static bool is_note_warning, is_note_welcome;

void ui_components_actions_bar_set_note (const char *text) {
    snprintf(note, sizeof(note), "%s", text);
    note_until = 0;
    is_note_warning = is_note_welcome = false;
}

void ui_components_actions_bar_set_welcome (const char *text) {
    ui_components_actions_bar_set_note(text);
    is_note_welcome = true;
}

void ui_components_actions_bar_set_warning (const char *text) {
    ui_components_actions_bar_set_note(text);
    is_note_warning = true;
}

bool ui_components_actions_bar_has_note (void) {
    return note[0] && (note_until == 0 || ui_clock_ticks() < note_until);
}

bool ui_components_actions_bar_has_warning (void) {
    return is_note_warning && ui_components_actions_bar_has_note();
}

static bool fits_between_hints (const char *text) {
    int longest = MAX(second_line_chars[0], second_line_chars[1]);
    return (2 * (longest + 1) + strlen(text)) * FONT_CHAR_WIDTH <= VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2);
}

/** Its time begins when it is drawn first. */
static bool has_note (void) {
    if (note[0] && note_until == 0) {
        note_until = ui_clock_ticks() + NOTE_TICKS;
    }
    return note[0] && ui_clock_ticks() < note_until;
}

void ui_components_actions_bar_note_draw (void) {
    if (look_is_active() && has_note()) {
        look_draw_note(note, is_note_warning, is_note_welcome);
    }
}

void ui_components_actions_bar_clock_draw (time_t now) {
    struct tm *local = now >= 0 ? localtime(&now) : NULL;
    // Without room, it waits for a screen that has it
    bool is_note = (look_is_active() || fits_between_hints(note)) && has_note();
    if (!local && !is_note) {
        return;
    }
    char text[32];
    if (is_note) {
        snprintf(text, sizeof(text), "%s", note);
    } else {
        time_text_date(local, false, text, sizeof(text));
    }
    if (look_is_active()) {
        is_note ? look_draw_note(text, is_note_warning, is_note_welcome) : look_draw_status(text);
    } else if (fits_between_hints(text)) {
        ui_components_actions_bar_text_draw(is_note && is_note_warning ? STL_YELLOW : STL_DEFAULT, ALIGN_CENTER, VALIGN_TOP, "\n%s", text);
    }
}

/**
 * @brief Draw the tabs.
 * 
 * @param text Array of tab text.
 * @param count Number of tabs.
 * @param selected Index of the selected tab.
 * @param width Width of each tab.
 */
void ui_components_tabs_draw(const char **text, int count, int selected, float width ) {
    if (look_is_active()) {
        look_draw_tabs(text, count, selected);
        return;
    }
    float starting_x = VISIBLE_AREA_X0;

    float x = starting_x;
    float y = OVERSCAN_HEIGHT;    
    float height = TAB_HEIGHT;

    // first draw the tabs that are not selected
    for(int i=0;i< count;i++) {
        if(i != selected) {
            ui_components_box_draw(
                x,
                y,
                x + width,
                y + height,
                active_theme.tab_inactive_bg
            );

            ui_components_border_draw_internal(
                x,
                y,
                x + width,
                y + height,
                active_theme.tab_inactive_border
            );
        }
        x += width;
    }
    
    // draw the selected tab (so it shows up on top of the others)
    if(selected >= 0 && selected < count) {
        x = starting_x + (width * selected);

        ui_components_box_draw(
            x,
            y,
            x + width,
            y + height,
            active_theme.tab_active_bg
        );

        ui_components_border_draw_internal(
            x,
            y,
            x + width,
            y + height,
            active_theme.tab_active_border
        );
    }

    // write the text on the tabs
    rdpq_textparms_t tab_textparms = {
        .width = width,
        .height = 24,
        .align = ALIGN_CENTER,
        .wrap = WRAP_NONE,
        .disable_aa_fix = true,
    };
    x = starting_x;
    for(int i=0;i< count;i++) {
        canvas_text(&tab_textparms, x, y, text[i], strlen(text[i]));
        x += width;
    }
}

void ui_component_value_editor(const char **header_text, const char **value_text, int count, int selected, float width_adjustment ) {
    float field_width = (VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2)) / width_adjustment;
    float starting_x = DISPLAY_CENTER_X - (field_width * count / 2.0f);

    float x = starting_x;
    float y = DISPLAY_CENTER_Y;    
    float height = TAB_HEIGHT;

    // first draw the values that are not selected
    for(int i=0;i< count;i++) {
        if(i != selected) {
            ui_components_box_draw(
                x,
                y,
                x + field_width,
                y + height + 24,
                active_theme.tab_inactive_bg
            );
        }
        x += field_width;
    }
    
    // draw the selected value (so it shows up on top of the others)
    if(selected >= 0 && selected < count) {
        x = starting_x + (field_width * selected);

        ui_components_box_draw(
            x,
            y,
            x + field_width,
            y + height + 24,
            active_theme.tab_active_bg
        );
    }

    // write the text on the value boxes
    rdpq_textparms_t value_textparms = {
        .width = field_width,
        .height = 24,
        .align = ALIGN_CENTER,
        .wrap = WRAP_NONE,
        .disable_aa_fix = true,
    };
    x = starting_x;
    for(int i=0;i< count;i++) {
        canvas_text(&value_textparms, x, y, header_text[i], strlen(header_text[i]));
        canvas_text(&value_textparms, x, y + 24, value_text[i], strlen(value_text[i]));
        x += field_width;
    }

    // draw the border around the value boxes
    ui_components_border_draw (starting_x, y, x, y + height + 24);
}
