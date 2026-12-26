/**
 * @file launch.c
 * @brief Loading screen: the cartridge of the game slides into the console.
 * @ingroup ui_components
 */

#include <stdlib.h>
#include <string.h>

#include "../ui_components.h"
#include "../fonts.h"
#include "constants.h"

#define SLOT_Y              (308)   // The cartridge disappears below this
#define SLOT_WIDTH          (300)
#define BASE_WIDTH       (360)
#define BASE_HEIGHT      (30)
#define TRAVEL              (72)    // How far the cartridge moves
#define SHELL_SIDE          (20)    // Plastic around the label
#define SHELL_TOP           (18)
#define SHELL_BOTTOM        (52)    // Of this, 40 pixels end up in the console
#define TITLE_Y             (356)
#define BAR_Y               (382)
#define BAR_WIDTH           (240)

/** A box with the light coming from the top left. */
static void draw_block (int x0, int y0, int x1, int y1, color_t light, color_t face, color_t dark) {
    ui_components_fill_rect(x0, y0, x1, y1, face);
    ui_components_fill_rect(x0, y0, x1, y0 + 2, light);
    ui_components_fill_rect(x0, y0, x0 + 2, y1, light);
    ui_components_fill_rect(x1 - 2, y0, x1, y1, dark);
}

static void draw_cartridge (int y, int label_width, int label_height, bool has_label) {
    const color_t light = RGBA32(0xB4, 0xB4, 0xB8, 0xFF);
    const color_t face = RGBA32(0x84, 0x84, 0x8A, 0xFF);
    const color_t dark = RGBA32(0x54, 0x54, 0x5A, 0xFF);

    int x0 = DISPLAY_CENTER_X - (label_width / 2) - SHELL_SIDE;
    int x1 = DISPLAY_CENTER_X + (label_width / 2) + SHELL_SIDE;

    // The rounded top, in steps
    static const uint8_t steps[] = { 26, 16, 10, 6 };
    for (int i = 0; i < 4; i++) {
        ui_components_fill_rect(x0 + steps[i], y + (i * 2), x1 - steps[i], y + (i * 2) + 2, i < 2 ? light : face);
        ui_components_fill_rect(x0 + steps[i], y + (i * 2), x0 + steps[i] + 8, y + (i * 2) + 2, light);
    }
    draw_block(x0, y + 8, x1, SLOT_Y, light, face, dark);
    ui_components_fill_rect(x0 + 8, y + 8, x1 - 2, y + 10, face);

    // Grips on both sides
    for (int i = 0; i < 5; i++) {
        int grip_y = y + 34 + (i * 14);
        ui_components_fill_rect(x0 + 5, grip_y, x0 + 13, grip_y + 4, dark);
        ui_components_fill_rect(x1 - 13, grip_y, x1 - 5, grip_y + 4, dark);
    }

    int label_x = DISPLAY_CENTER_X - (label_width / 2);
    int label_y = y + SHELL_TOP;
    ui_components_fill_rect(label_x - 2, label_y - 2, label_x + label_width + 2, label_y + label_height + 2, dark);
    if (!has_label) {
        ui_components_fill_rect(label_x, label_y, label_x + label_width, label_y + label_height, RGBA32(0x18, 0x24, 0x68, 0xFF));
    }
}

static void draw_console (bool on) {
    const color_t light = RGBA32(0x58, 0x58, 0x64, 0xFF);
    const color_t face = RGBA32(0x34, 0x34, 0x3E, 0xFF);
    const color_t dark = RGBA32(0x1C, 0x1C, 0x24, 0xFF);

    int x0 = DISPLAY_CENTER_X - (BASE_WIDTH / 2);
    int x1 = DISPLAY_CENTER_X + (BASE_WIDTH / 2);
    draw_block(x0, SLOT_Y + 6, x1, SLOT_Y + BASE_HEIGHT, light, face, dark);
    draw_block(DISPLAY_CENTER_X - (SLOT_WIDTH / 2), SLOT_Y, DISPLAY_CENTER_X + (SLOT_WIDTH / 2), SLOT_Y + 10, light, face, dark);
    ui_components_fill_rect(DISPLAY_CENTER_X - 5, SLOT_Y + 16, DISPLAY_CENTER_X + 5, SLOT_Y + 22,
        on ? RGBA32(0xFF, 0x30, 0x20, 0xFF) : RGBA32(0x50, 0x14, 0x14, 0xFF));
}

void ui_components_launch_draw (float progress, const char *title, surface_t *label) {
    progress = progress < 0.0f ? 0.0f : progress > 1.0f ? 1.0f : progress;

    int label_width = label ? label->width : BOXART_WIDTH;
    int label_height = label ? label->height : BOXART_HEIGHT;
    // Sliding fast first and slowing down looks like pushing it in.
    float left = (1.0f - progress) * (1.0f - progress);
    int y = SLOT_Y - (SHELL_TOP + label_height + SHELL_BOTTOM - 40) - (int)(TRAVEL * left);
    int bar_x = DISPLAY_CENTER_X - (BAR_WIDTH / 2);

    ui_components_fill_begin();
    draw_cartridge(y, label_width, label_height, label != NULL);
    draw_console(progress >= 1.0f);
    ui_components_fill_rect(bar_x, BAR_Y, bar_x + BAR_WIDTH, BAR_Y + 6, RGBA32(0x34, 0x34, 0x3E, 0xFF));
    ui_components_fill_rect(bar_x, BAR_Y, bar_x + (int)(BAR_WIDTH * progress), BAR_Y + 6, PROGRESSBAR_DONE_COLOR);
    ui_components_fill_end();

    rdpq_textparms_t parms = {
        .style_id = STL_DEFAULT,
        .width = VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2),
        .height = 20,
        .align = ALIGN_CENTER,
        .wrap = WRAP_ELLIPSES,
    };
    int title_x = VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL;
    int title_y = TITLE_Y;
    if (label) {
        rdpq_mode_push();
            rdpq_set_mode_copy(false);
            rdpq_tex_blit(label, DISPLAY_CENTER_X - (label_width / 2), y + SHELL_TOP, NULL);
        rdpq_mode_pop();
    } else {
        // The name goes on the cartridge
        parms.width = label_width - 12;
        parms.height = label_height - 12;
        parms.valign = VALIGN_CENTER;
        parms.wrap = WRAP_WORD;
        title_x = DISPLAY_CENTER_X - (parms.width / 2);
        title_y = y + SHELL_TOP + 6;
    }

    if (title && title[0]) {
        char *escaped = ui_components_text_escape(title);
        const char *text = escaped ? escaped : title;
        rdpq_text_printn(&parms, FNT_DEFAULT, title_x, title_y, text, strlen(text));
        free(escaped);
    }
}
