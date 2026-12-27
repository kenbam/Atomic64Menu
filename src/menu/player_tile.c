/**
 * @file player_tile.c
 * @brief A player as a colored tile with a large first letter
 * @ingroup menu
 */

#include <ctype.h>
#include <stdint.h>
#include <string.h>

#include <libdragon.h>

#include "canvas.h"
#include "look.h"
#include "player_tile.h"
#include "players.h"
#include "ui_components.h"
#include "utils/utils.h"

#define LETTER_COLUMNS  (5)
#define LETTER_ROWS     (7)
#define BLOCK           (10)
#define BLOCK_SMALL     (8)
#define FRAME_GAP       (3)
#define INK             RGBA32(0x14, 0x10, 0x18, 0xFF)

static const color_t colors[PLAYER_COLORS] = {
    { 0x86, 0xB4, 0xF0, 0xFF }, { 0xEC, 0x8B, 0x80, 0xFF }, { 0x96, 0xD0, 0x7C, 0xFF }, { 0xEE, 0xD3, 0x62, 0xFF },
    { 0xBC, 0xA0, 0xEE, 0xFF }, { 0xF0, 0xAC, 0x66, 0xFF }, { 0x74, 0xD0, 0xC2, 0xFF }, { 0xEF, 0xA0, 0xCC, 0xFF },
};

/** Columns from left to right, the top row is the lowest bit. */
static const uint8_t letters[26][LETTER_COLUMNS] = {
    { 0x7E, 0x09, 0x09, 0x09, 0x7E }, { 0x7F, 0x49, 0x49, 0x49, 0x36 }, { 0x3E, 0x41, 0x41, 0x41, 0x22 }, { 0x7F, 0x41, 0x41, 0x41, 0x3E },
    { 0x7F, 0x49, 0x49, 0x49, 0x41 }, { 0x7F, 0x09, 0x09, 0x09, 0x01 }, { 0x3E, 0x41, 0x49, 0x49, 0x7A }, { 0x7F, 0x08, 0x08, 0x08, 0x7F },
    { 0x00, 0x41, 0x7F, 0x41, 0x00 }, { 0x20, 0x40, 0x41, 0x3F, 0x01 }, { 0x7F, 0x08, 0x14, 0x22, 0x41 }, { 0x7F, 0x40, 0x40, 0x40, 0x40 },
    { 0x7F, 0x02, 0x0C, 0x02, 0x7F }, { 0x7F, 0x04, 0x08, 0x10, 0x7F }, { 0x3E, 0x41, 0x41, 0x41, 0x3E }, { 0x7F, 0x09, 0x09, 0x09, 0x06 },
    { 0x3E, 0x41, 0x51, 0x21, 0x5E }, { 0x7F, 0x09, 0x19, 0x29, 0x46 }, { 0x26, 0x49, 0x49, 0x49, 0x32 }, { 0x01, 0x01, 0x7F, 0x01, 0x01 },
    { 0x3F, 0x40, 0x40, 0x40, 0x3F }, { 0x1F, 0x20, 0x40, 0x20, 0x1F }, { 0x7F, 0x20, 0x18, 0x20, 0x7F }, { 0x63, 0x14, 0x08, 0x14, 0x63 },
    { 0x07, 0x08, 0x70, 0x08, 0x07 }, { 0x61, 0x51, 0x49, 0x45, 0x43 },
};
static const uint8_t digits[10][LETTER_COLUMNS] = {
    { 0x3E, 0x51, 0x49, 0x45, 0x3E }, { 0x00, 0x42, 0x7F, 0x40, 0x00 }, { 0x42, 0x61, 0x51, 0x49, 0x46 }, { 0x21, 0x41, 0x45, 0x4B, 0x31 },
    { 0x18, 0x14, 0x12, 0x7F, 0x10 }, { 0x27, 0x45, 0x45, 0x45, 0x39 }, { 0x3C, 0x4A, 0x49, 0x49, 0x30 }, { 0x01, 0x71, 0x09, 0x05, 0x03 },
    { 0x36, 0x49, 0x49, 0x49, 0x36 }, { 0x06, 0x49, 0x49, 0x29, 0x1E },
};
static const uint8_t plus[LETTER_COLUMNS] = { 0x08, 0x08, 0x3E, 0x08, 0x08 };

typedef struct {
    int16_t x, y, block;
    uint8_t columns[LETTER_COLUMNS];
} big_letter_t;

static void draw_blocks (const void *data, const area_t *clip) {
    const big_letter_t *letter = data;
    rdpq_set_mode_fill(INK);
    for (int column = 0; column < LETTER_COLUMNS; column++) {
        for (int row = 0; row < LETTER_ROWS; row++) {
            int length = 0;
            while (row + length < LETTER_ROWS && (letter->columns[column] >> (row + length) & 1)) {
                length++;
            }
            int x0 = letter->x + column * letter->block, y0 = letter->y + row * letter->block;
            int x1 = MIN(x0 + letter->block, clip->x1), y1 = MIN(y0 + length * letter->block, clip->y1);
            x0 = MAX(x0, clip->x0);
            y0 = MAX(y0, clip->y0);
            if (length > 0 && x0 < x1 && y0 < y1) {
                rdpq_fill_rectangle(x0, y0, x1, y1);
            }
            row += length;
        }
    }
}

static const uint8_t *find_letter (char first, bool is_new) {
    char letter = toupper((unsigned char)first);
    return is_new ? plus
        : letter >= 'A' && letter <= 'Z' ? letters[letter - 'A']
        : letter >= '0' && letter <= '9' ? digits[letter - '0'] : NULL;
}

void player_letter_draw (int x, int y, int block, const char *name, bool is_new) {
    const uint8_t *columns = find_letter(name[0], is_new);
    if (columns) {
        // All bytes are compared, so the ones between the members must be the same each time.
        big_letter_t letter;
        memset(&letter, 0, sizeof(letter));
        letter.block = block;
        int width = LETTER_COLUMNS * block, height = LETTER_ROWS * block;
        letter.x = x - (width / 2);
        letter.y = y - (height / 2);
        memcpy(letter.columns, columns, sizeof(letter.columns));
        canvas_custom((area_t) { letter.x, letter.y, letter.x + width, letter.y + height }, draw_blocks, &letter, sizeof(letter));
    } else if (name[0]) {
        char text[8];
        size_t length = 1;
        while ((name[length] & 0xC0) == 0x80 && length < sizeof(text) - 1) {
            length++;
        }
        snprintf(text, sizeof(text), "%.*s", (int)length, name);
        canvas_line(STL_INK, ALIGN_CENTER, x - (PLAYER_TILE_WIDTH / 2), y - 9, PLAYER_TILE_WIDTH, text, NULL);
    }
}

void player_tile_draw (int x, int y, int height, int color, const char *name, bool is_named, bool selected) {
    bool is_new = color == PLAYER_TILE_NEW;
    look_player_t tile = {
        .x = x, .y = y, .w = PLAYER_TILE_WIDTH, .h = height, .color = is_new ? RGBA32(0xD0, 0xD0, 0xD0, 0xFF) : colors[color],
        .name = name, .is_new = is_new, .is_named = is_named, .selected = selected,
    };
    if (look_draw_player(&tile)) {
        return;
    }
    if (selected) {
        ui_components_border_draw(x - FRAME_GAP, y - FRAME_GAP, x + PLAYER_TILE_WIDTH + FRAME_GAP, y + height + FRAME_GAP);
    }
    canvas_fill(x, y, x + PLAYER_TILE_WIDTH, y + height, tile.color);
    player_letter_draw(x + (PLAYER_TILE_WIDTH / 2), y + (height / 2), height < PLAYER_TILE_HEIGHT ? BLOCK_SMALL : BLOCK, name, is_new);
    if (is_named) {
        canvas_line(selected ? STL_DEFAULT : STL_GRAY, ALIGN_CENTER, x - 4, y + height + 8, PLAYER_TILE_WIDTH + 8, name, NULL);
    }
}
