/**
 * @file name_keyboard.c
 * @brief A keyboard to type a short name, on a page of its own
 * @ingroup menu
 */

#include <ctype.h>
#include <string.h>

#include <libdragon.h>

#include "look.h"
#include "name_keyboard.h"
#include "player_tile.h"
#include "sound.h"
#include "ui_components.h"
#include "ui_components/constants.h"

#define KEY_ROWS        (3)
#define KEY_COLUMNS     (12)
#define KEY_WIDTH       (44)
#define KEY_INNER_WIDTH (34)
#define KEY_HEIGHT      (34)
#define KEYS_X          (DISPLAY_CENTER_X - 245)
#define TILE_X          (DISPLAY_CENTER_X - PLAYER_TILE_WIDTH / 2)
#define TILE_Y          (58)
#define NAME_Y          (148)
#define NOTE_Y          (170)
#define KEYS_Y          (204)
#define TEXT_SIZE       (64)

static const char keys[KEY_ROWS][KEY_COLUMNS + 1] = { "ABCDEFGHIJKL", "MNOPQRSTUVWX", "YZ0123456789" };

static char text[TEXT_SIZE];
static int letters_max;
static int key_row, key_column;

void name_keyboard_open (const char *name, int length_max) {
    snprintf(text, sizeof(text), "%s", name);
    letters_max = length_max;
    key_row = key_column = 0;
}

const char *name_keyboard_text (void) {
    return text;
}

static int count_letters (void) {
    int count = 0;
    for (const char *c = text; *c; c++) {
        count += (*c & 0xC0) != 0x80;
    }
    return count;
}

/** The first letter of each word is a capital. */
static bool type (char key) {
    size_t length = strlen(text);
    bool starts_word = length == 0 || text[length - 1] == ' ';
    if (count_letters() >= letters_max || length + 1 >= sizeof(text) || (key == ' ' && starts_word)) {
        return false;
    }
    text[length] = starts_word ? key : tolower((unsigned char)key);
    text[length + 1] = '\0';
    return true;
}

static void delete_letter (void) {
    size_t length = strlen(text);
    while (length > 0 && (text[--length] & 0xC0) == 0x80);
    text[length] = '\0';
}

name_keyboard_result_t name_keyboard_process (menu_t *menu) {
    if (menu->actions.settings) {
        if (text[strspn(text, " ")]) {
            sound_play_effect(SFX_ENTER);
            return NAME_KEYBOARD_DONE;
        }
        sound_play_effect(SFX_ERROR);
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        if (!text[0]) {
            return NAME_KEYBOARD_CANCELED;
        }
        delete_letter();
    } else if (menu->actions.enter || menu->actions.options) {
        bool typed = type(menu->actions.enter ? keys[key_row][key_column] : ' ');
        sound_play_effect(typed ? SFX_ENTER : SFX_ERROR);
    } else if (menu->actions.go_left || menu->actions.go_right) {
        key_column = (key_column + (menu->actions.go_right ? 1 : KEY_COLUMNS - 1)) % KEY_COLUMNS;
        sound_play_effect(SFX_CURSOR);
    } else if (menu->actions.go_up || menu->actions.go_down) {
        key_row = (key_row + (menu->actions.go_down ? 1 : KEY_ROWS - 1)) % KEY_ROWS;
        sound_play_effect(SFX_CURSOR);
    }
    return NAME_KEYBOARD_OPEN;
}

void name_keyboard_draw (int color, const char *note) {
    player_tile_draw(TILE_X, TILE_Y, PLAYER_TILE_HEIGHT_SMALL, color, text, false, false);
    char shown[TEXT_SIZE + 1];
    snprintf(shown, sizeof(shown), "%s_", text);
    canvas_line(look_page_style(STL_DEFAULT), ALIGN_CENTER, VISIBLE_AREA_X0, NAME_Y, VISIBLE_AREA_WIDTH, shown, NULL);
    canvas_line(look_page_style(STL_GRAY), ALIGN_CENTER, VISIBLE_AREA_X0, NOTE_Y, VISIBLE_AREA_WIDTH, note, NULL);

    int bar_x = KEYS_X + (key_column * KEY_WIDTH) - 14;
    int bar_y = KEYS_Y + (key_row * KEY_HEIGHT) - 3;
    if (!look_has_selection()) {
        // Some themes have a very dark bar.
        ui_components_border_draw(bar_x, bar_y, bar_x + KEY_INNER_WIDTH, bar_y + 25);
    }
    ui_components_selected_row_draw(bar_x, bar_y, bar_x + KEY_INNER_WIDTH, bar_y + 25);
    for (int row = 0; row < KEY_ROWS; row++) {
        for (int column = 0; column < KEY_COLUMNS; column++) {
            char key[2] = { keys[row][column] };
            menu_font_style_t style = look_page_style(STL_DEFAULT);
            if (row == key_row && column == key_column) {
                style = ui_components_selected_row_style(STL_DEFAULT);
            }
            canvas_line(style, ALIGN_CENTER,
                KEYS_X + (column * KEY_WIDTH) - 14, KEYS_Y + (row * KEY_HEIGHT), KEY_INNER_WIDTH, key, NULL);
        }
    }
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "A: Type\nB: %s", text[0] ? "Delete" : "Cancel");
    ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "Start: Done\nR: Space");
}
