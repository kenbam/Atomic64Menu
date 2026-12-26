/**
 * @file context_menu.c
 * @brief Implementation of the context menu UI component.
 * @ingroup ui_components
 */

#include "../look.h"
#include "../ui_components.h"
#include <string.h>

#include "../fonts.h"
#include "../sound.h"
#include "constants.h"

/**
 * @brief Get the current submenu from a context menu component.
 *
 * @param cm Pointer to the context menu component.
 * @return Pointer to the current submenu (deepest submenu in the chain).
 */
static component_context_menu_t *get_current_submenu(component_context_menu_t *cm) {
    while (cm->submenu != NULL) {
        cm = cm->submenu;
    }
    return cm;
}

/**
 * @brief Initialize the context menu component.
 *
 * @param cm Pointer to the context menu component.
 */
void ui_components_context_menu_init(component_context_menu_t *cm) {
    cm->row_selected = -1;
    cm->row_count = 0;
    cm->hide_pending = false;
    cm->parent = NULL;
    cm->submenu = NULL;
    for (int i = 0; (cm->list[i].text) != NULL; i++) {
        cm->row_count += 1;
    }
}

/**
 * @brief Show the context menu component (reset selection and submenu).
 *
 * @param cm Pointer to the context menu component.
 */
void ui_components_context_menu_show(component_context_menu_t *cm) {
    cm->row_selected = 0;
    cm->submenu = NULL;
}

static bool is_selectable(const component_context_menu_t *cm, int row) {
    return cm->list[row].action || cm->list[row].submenu;
}

/** From the last row to the first one and back, but not while the button is held. */
static void move_selection(menu_t *menu, component_context_menu_t *cm) {
    int row = cm->row_selected;
    do {
        row += menu->actions.go_down ? 1 : -1;
        if (row < 0 || row >= cm->row_count) {
            if (menu->actions.repeated) {
                return;
            }
            row = row < 0 ? cm->row_count - 1 : 0;
        }
    } while (row != cm->row_selected && !is_selectable(cm, row));

    if (row != cm->row_selected) {
        cm->row_selected = row;
        if (cm->preview) {
            cm->preview(menu, cm->list[row].arg);
        }
        sound_play_effect(SFX_CURSOR);
    }
}

/** Nothing was chosen: show what is really set. */
static void end_preview(menu_t *menu, component_context_menu_t *cm) {
    if (cm->preview && cm->get_default_selection) {
        cm->preview(menu, cm->list[cm->get_default_selection(menu)].arg);
    }
}

/**
 * @brief Process the context menu actions (navigation, selection, etc).
 *
 * @param menu Pointer to the menu structure.
 * @param cm Pointer to the context menu component.
 * @return true if the context menu is processed, false otherwise.
 */
bool ui_components_context_menu_process(menu_t *menu, component_context_menu_t *cm) {
    if (!cm || (cm->row_selected < 0)) {
        return false;
    }

    if (cm->hide_pending) {
        // The view may have stopped drawing it.
        cm->hide_pending = false;
        cm->row_selected = -1;
        return false;
    }

    component_context_menu_t *top = cm;

    cm = get_current_submenu(cm);

    if (menu->actions.back || menu->actions.settings) {
        end_preview(menu, cm);
        if (cm->parent && menu->actions.back) {
            cm->parent->submenu = NULL;
        } else {
            top->hide_pending = true;
        }
        sound_play_effect(SFX_EXIT);
    } else if (menu->actions.enter && is_selectable(cm, cm->row_selected)) {
        if (cm->list[cm->row_selected].submenu) {
            cm->submenu = cm->list[cm->row_selected].submenu;
            ui_components_context_menu_init(cm->submenu);
            cm->submenu->title = cm->list[cm->row_selected].text;
            // Use custom default selection if available, otherwise default to 0
            if (cm->submenu->get_default_selection) {
                cm->submenu->row_selected = cm->submenu->get_default_selection(menu);
            } else {
                cm->submenu->row_selected = 0;
            }
            cm->submenu->parent = cm;
        } else {
            cm->list[cm->row_selected].action(menu, cm->list[cm->row_selected].arg);
            top->hide_pending = true;
        }
        sound_play_effect(SFX_ENTER);
    } else if (menu->actions.go_up || menu->actions.go_down) {
        move_selection(menu, cm);
    }

    return true;
}

/**
 * @brief Draw the context menu UI component.
 *
 * @param cm Pointer to the context menu component.
 */
void ui_components_context_menu_draw(component_context_menu_t *cm) {
    if (!cm || (cm->row_selected < 0)) {
        return;
    }

    component_context_menu_t *top = cm;

    cm = get_current_submenu(cm);

    look_begin_dialog();
    fonts_begin(
        &(rdpq_textparms_t) {
            .width = VISIBLE_AREA_WIDTH,
            .height = VISIBLE_AREA_HEIGHT,
            .align = ALIGN_CENTER,
            .valign = VALIGN_CENTER,
            .line_spacing = TEXT_LINE_SPACING_ADJUST,
            .disable_aa_fix = true,
        }
    );

    int title_lines = cm->title ? 1 : 0;
    if (cm->title) {
        // Without the arrow or the dots of the row it comes from
        size_t length = strcspn(cm->title, "▶");
        while (length > 0 && (cm->title[length - 1] == ' ' || cm->title[length - 1] == '.')) {
            length--;
        }
        fonts_add(STL_YELLOW, cm->title, length);
        rdpq_paragraph_builder_newline();
    }

    for (int i = 0; i < cm->row_count; i++) {
        const char *text = cm->list[i].text;
        fonts_add(!is_selectable(cm, i) ? STL_GRAY : i == cm->row_selected ? look_dialog_selected_style() : STL_DEFAULT, text, strlen(text));
        if (cm->list[i + 1].text != NULL) {
            rdpq_paragraph_builder_newline();
        }
    }

    rdpq_paragraph_t *layout = fonts_end();

    int width = layout->bbox.x1 - layout->bbox.x0 + MESSAGEBOX_MARGIN;
    int height = layout->bbox.y1 - layout->bbox.y0 + MESSAGEBOX_MARGIN;

    ui_components_dialog_draw(width, height);

    int highlight_x0 = DISPLAY_CENTER_X - (width / 2);
    int highlight_x1 = DISPLAY_CENTER_X + (width / 2);
    int highlight_height = (layout->bbox.y1 - layout->bbox.y0) / layout->nlines;
    int highlight_y = VISIBLE_AREA_Y0 + layout->bbox.y0 + ((cm->row_selected + title_lines) * highlight_height);

    if (look_is_active()) {
        look_draw_selection((area_t) { highlight_x0, highlight_y, highlight_x1, highlight_y + highlight_height });
    } else ui_components_box_draw(
        highlight_x0,
        highlight_y,
        highlight_x1,
        highlight_y + highlight_height,
        ui_components_context_menu_highlight_color()
    );

    canvas_paragraph(layout, VISIBLE_AREA_X0, VISIBLE_AREA_Y0, true);

    if (top->hide_pending) {
        top->hide_pending = false;
        top->row_selected = -1;
    }
}
