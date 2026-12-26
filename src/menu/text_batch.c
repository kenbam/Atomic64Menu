/**
 * @file text_batch.c
 * @brief Lines of text that are drawn together
 * @ingroup menu
 */

#include <string.h>

#include "fonts.h"
#include "text_batch.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define LINES_MAX       (40)            // Fewer than LINE_LAYOUTS, so that all of them are still valid
#define KEYS_MAX        (TEXT_RUNS_MAX)
#define SETUPS_MAX      (64)
#define SETUP_RESERVE   (96 * 1024)     // Far more than a block for a texture needs
#define OFF_SCREEN      (1000)
#define NO_COMMAND      (0xC0000000)
#define TEXTURE_RECTANGLE   (0xE4000000)
#define ONE_TO_ONE      (0x04000400)    // A texel for each pixel

_Static_assert(LINES_MAX < LINE_LAYOUTS, "Lines would be replaced before they are drawn");

typedef struct {
    uint32_t w[4];
} rectangle_t;

_Static_assert(sizeof(rectangle_t) == TEXT_BATCH_CHAR_BYTES, "One command for each character");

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
    int first, next;            // Where the characters go
    int glyph;                  // Any of them
    rspq_block_t *setup;
} keys[KEYS_MAX];
static int key_count = 0;

/** Loading a texture and setting a color, for each key that was ever drawn. */
static struct {
    uint16_t key;
    rspq_block_t *block;
} setups[SETUPS_MAX];
static int setup_count = 0;
static int setup_colors = 0;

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
    const line_char_t *first = line->chars;
    for (int i = 0; i < line->group_count; i++) {
        uint16_t key = get_key(&line->groups[i], style);
        int found = find_key(key);
        if (found == key_count) {
            keys[key_count].key = key;
            keys[key_count].glyph = first->glyph;
            keys[key_count++].count = 0;
        }
        keys[found].count += line->groups[i].count;
        first += line->groups[i].count;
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
    int first = 0;
    for (int i = 0; i < key_count; i++) {
        keys[i].first = keys[i].next = first;
        first += keys[i].count;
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

static void put_rectangle (rectangle_t *out, const font_glyph_t *glyph, int x, int y) {
    int x1 = x + glyph->x1, y1 = y + glyph->y1;
    x += glyph->x0;
    y += glyph->y0;
    // The RDP has no negative coordinates.
    int x0 = MAX(x, 0), y0 = MAX(y, 0);
    if (x0 >= x1 || y0 >= y1 || x1 > 1023 || y1 > 1023) {
        out->w[0] = out->w[2] = NO_COMMAND;
        out->w[1] = out->w[3] = 0;
        return;
    }
    out->w[0] = TEXTURE_RECTANGLE | (x1 << 14) | (y1 << 2);
    out->w[1] = (glyph->tile << 24) | (x0 << 14) | (y0 << 2);
    out->w[2] = ((glyph->s + x0 - x) << 21) | ((glyph->t + y0 - y) << 5);
    out->w[3] = ONE_TO_ONE;
}

static void free_block (void *block) {
    rspq_block_free(block);
}

void text_batch_start_frame (void) {
    if (setup_colors != fonts_get_colors_version() || setup_count > SETUPS_MAX - 16) {
        while (setup_count > 0) {
            rdpq_call_deferred(free_block, setups[--setup_count].block);
        }
        setup_colors = fonts_get_colors_version();
    }
}

/** Get what is needed before the characters of each key. Returns false without memory. */
static bool find_setups (void) {
    for (int i = 0; i < key_count; i++) {
        int found = 0;
        while (found < setup_count && setups[found].key != keys[i].key) {
            found++;
        }
        if (found == setup_count) {
            if (setup_count == SETUPS_MAX || !memory_is_free(SETUP_RESERVE)) {
                return false;
            }
            // libdragon only does this together with a character, so draw one that is not visible.
            struct {
                rdpq_paragraph_t paragraph;
                rdpq_paragraph_char_t room[2];
            } one = { .paragraph.nchars = 1 };
            one.paragraph.chars[0] = make_char(keys[i].key, OFF_SCREEN, OFF_SCREEN, keys[i].glyph);
            one.paragraph.chars[1] = (rdpq_paragraph_char_t) { 0 };
            rspq_block_begin();
            rdpq_paragraph_render(&one.paragraph, 0, 0);
            setups[setup_count].key = keys[i].key;
            setups[setup_count++].block = rspq_block_end();
        }
        keys[i].setup = setups[found].block;
    }
    return true;
}

/** All of it gets written, so the CPU doesn't have to read it first. */
static inline void claim_cache_line (rectangle_t *rectangle) {
    _Static_assert(sizeof(rectangle_t) == 16, "This is the size of a line");
    const int create_dirty_exclusive = 0x0D;
    asm volatile ("cache %0, (%1)" : : "i" (create_dirty_exclusive), "r" (rectangle) : "memory");
}

int text_batch_put (void *buffer, text_run_t *runs) {
    const font_glyph_t *glyphs = fonts_get_glyphs();
    if (!glyphs || !find_setups()) {
        return 0;
    }
    sort_keys();
    rectangle_t *rectangles = buffer;
    for (int i = 0; i < line_count; i++) {
        const line_layout_t *line = lines[i].line;
        const line_char_t *c = line->chars;
        for (int g = 0; g < line->group_count; g++) {
            typeof(keys[0]) *key = &keys[find_key(get_key(&line->groups[g], lines[i].style))];
            rectangle_t *out = &rectangles[key->next];
            key->next += line->groups[g].count;
            for (int j = 0; j < line->groups[g].count; j++, c++, out++) {
                claim_cache_line(out);
                put_rectangle(out, &glyphs[c->glyph], lines[i].x + c->x, lines[i].y);
            }
        }
    }
    data_cache_hit_writeback(buffer, char_count * sizeof(rectangle_t));

    int count = key_count;
    for (int i = 0; i < count; i++) {
        runs[i] = (text_run_t) { .setup = keys[i].setup, .commands = &rectangles[keys[i].first], .size = keys[i].count * sizeof(rectangle_t) };
    }
    forget_lines();
    return count;
}
