/**
 * @file text_batch.c
 * @brief Lines of text that are drawn together
 * @ingroup menu
 */

#include <string.h>

#include "fonts.h"
#include "text_batch.h"

#define LINES_MAX       (40)            // Fewer than LINE_LAYOUTS, so that all of them are still valid
#define KEYS_MAX        (32)

_Static_assert(LINES_MAX < LINE_LAYOUTS, "Lines would be replaced before they are drawn");

static struct {
    const line_layout_t *line;
    int16_t x, y;
    uint8_t style;
} lines[LINES_MAX];
static int line_count = 0;
static int char_count = 0;

/** A texture and a color. */
static struct {
    uint16_t key;
    int count;
} keys[KEYS_MAX];
static int key_count = 0;

static uint16_t get_key (const line_group_t *group, int style) {
    return (group->atlas << 8) | (group->is_note ? STL_GRAY : style);
}

static int find_key (uint16_t key) {
    int i = 0;
    while (i < key_count && keys[i].key != key) {
        i++;
    }
    return i;
}

int text_batch_count (void) {
    return char_count;
}

bool text_batch_add (const line_layout_t *line, int x, int y, int style) {
    if (line_count == LINES_MAX || key_count + line->group_count > KEYS_MAX) {
        return false;
    }
    for (int i = 0; i < line->group_count; i++) {
        uint16_t key = get_key(&line->groups[i], style);
        int found = find_key(key);
        if (found == key_count) {
            keys[key_count].key = key;
            keys[key_count++].count = 0;
        }
        keys[found].count += line->groups[i].count;
    }
    lines[line_count].line = line;
    lines[line_count].x = x;
    lines[line_count].y = y + line->y;
    lines[line_count++].style = style;
    char_count += line->count;
    return true;
}

static rdpq_paragraph_char_t make_char (uint16_t key, int x, int y, int glyph) {
    return (rdpq_paragraph_char_t) { .font_id = FNT_DEFAULT, .atlas_id = key >> 8, .style_id = key & 0xFF, .x = x, .y = y, .glyph = glyph };
}

/** Outlines overlap, so the order has to be the same with any other lines in the batch. */
static void sort_keys (void) {
    for (int i = 1; i < key_count; i++) {
        for (int j = i; j > 0 && keys[j].key < keys[j - 1].key; j--) {
            typeof(keys[0]) other = keys[j];
            keys[j] = keys[j - 1];
            keys[j - 1] = other;
        }
    }
}

static void forget_lines (void) {
    line_count = char_count = key_count = 0;
}

void text_batch_draw (void) {
    static struct {
        rdpq_paragraph_t paragraph;
        rdpq_paragraph_char_t room[LINE_CHARS_MAX + 1];
    } part;
    sort_keys();
    for (int k = 0; k < key_count; k++) {
        int count = 0;
        for (int i = 0; i < line_count; i++) {
            const line_char_t *c = lines[i].line->chars;
            for (int g = 0; g < lines[i].line->group_count; g++) {
                const line_group_t *group = &lines[i].line->groups[g];
                bool wanted = get_key(group, lines[i].style) == keys[k].key;
                for (int j = 0; j < group->count; j++, c++) {
                    if (!wanted) {
                        continue;
                    }
                    if (count == LINE_CHARS_MAX) {
                        part.paragraph.chars[count] = (rdpq_paragraph_char_t) { 0 };
                        part.paragraph.nchars = count;
                        rdpq_paragraph_render(&part.paragraph, 0, 0);
                        count = 0;
                    }
                    part.paragraph.chars[count++] = make_char(keys[k].key, lines[i].x + c->x, lines[i].y, c->glyph);
                }
            }
        }
        part.paragraph.chars[count] = (rdpq_paragraph_char_t) { 0 };
        part.paragraph.nchars = count;
        rdpq_paragraph_render(&part.paragraph, 0, 0);
    }
    forget_lines();
}
