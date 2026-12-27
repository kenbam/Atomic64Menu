/**
 * @file line_layout.c
 * @brief Where the characters of a line of text go
 * @ingroup menu
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "fonts.h"
#include "line_layout.h"

#define TEXT_MAX        (160)           // Bytes

typedef struct {
    uint8_t align;
    uint8_t length, note_length;
    bool fits;                          // Otherwise the layout is not valid
    int16_t width;
    char text[TEXT_MAX];                // The note follows directly
    line_layout_t line;
} layout_t;

static layout_t *layouts = NULL;
static uint32_t hashes[LINE_LAYOUTS];   // 0 when unused. Apart from the rest, to look through them quickly
static uint32_t last_used[LINE_LAYOUTS];
static uint32_t use_clock = 0;

static uint32_t hash_text (uint32_t hash, const char *text, size_t length) {
    for (size_t i = 0; i < length; i++) {
        hash = (hash ^ (uint8_t)text[i]) * 0x01000193;
    }
    return hash;
}

rdpq_paragraph_t *line_layout_build (int style, int note_style, rdpq_align_t align, int width, const char *text, const char *note) {
    fonts_begin(&(rdpq_textparms_t) {
        .style_id = style,
        .width = width,
        .height = 2 * fonts_get_line_height(),      // Only the first line gets used
        .align = align,
        .wrap = WRAP_ELLIPSES,
        .disable_aa_fix = true,
    });
    fonts_add(style, text, strlen(text));
    if (note && note[0]) {
        fonts_add(note_style, "  ", 2);
        fonts_add(note_style, note, strlen(note));
    }
    return fonts_end();
}

static bool keep (line_layout_t *line, const rdpq_paragraph_t *paragraph) {
    if (paragraph->nchars > LINE_CHARS_MAX) {
        return false;
    }
    int x = lroundf(paragraph->x0);
    line->y = lroundf(paragraph->y0) + (paragraph->nchars > 0 ? paragraph->chars[0].y : 0);
    line->count = paragraph->nchars;
    line->group_count = 0;
    line->needs_libdragon = false;
    line_group_t *group = NULL;
    for (int i = 0; i < paragraph->nchars; i++) {
        const rdpq_paragraph_char_t *c = &paragraph->chars[i];
        bool is_note = c->style_id != STL_DEFAULT;
        if (c->y != paragraph->chars[0].y) {
            return false;
        }
        if (!group || group->atlas != c->atlas_id || group->is_note != is_note) {
            if (line->group_count == LINE_GROUPS_MAX) {
                return false;
            }
            group = &line->groups[line->group_count++];
            *group = (line_group_t) { .atlas = c->atlas_id, .is_note = is_note };
            line->needs_libdragon |= fonts_loads_each_glyph(FNT_DEFAULT, c->atlas_id);
        }
        group->count++;
        line->chars[i] = (line_char_t) { .x = x + c->x, .glyph = c->glyph };
    }
    return true;
}

void line_layout_free (void) {
    free(layouts);
    layouts = NULL;
    memset(hashes, 0, sizeof(hashes));
}

const line_layout_t *line_layout_get (rdpq_align_t align, int width, const char *text, const char *note) {
    note = note ? note : "";
    size_t length = strlen(text);
    size_t note_length = strlen(note);
    if (length + note_length > TEXT_MAX) {
        return NULL;
    }
    layouts = layouts ? layouts : malloc(LINE_LAYOUTS * sizeof(*layouts));
    if (!layouts) {
        return NULL;
    }

    uint32_t hash = hash_text(0x811C9DC5 ^ (width << 8) ^ (align << 4), text, length);
    hash = hash_text(hash ^ (length << 16), note, note_length) | 1;
    int oldest = 0;
    for (int i = 0; i < LINE_LAYOUTS; i++) {
        const layout_t *it = &layouts[i];
        if (hashes[i] == hash && it->align == align && it->width == width && it->length == length && it->note_length == note_length
            && memcmp(it->text, text, length) == 0 && memcmp(it->text + length, note, note_length) == 0) {
            last_used[i] = ++use_clock;
            return it->fits ? &it->line : NULL;
        }
        oldest = last_used[i] < last_used[oldest] ? i : oldest;
    }

    layout_t *it = &layouts[oldest];
    hashes[oldest] = hash;
    last_used[oldest] = ++use_clock;
    it->align = align;
    it->width = width;
    it->length = length;
    it->note_length = note_length;
    memcpy(it->text, text, length);
    memcpy(it->text + length, note, note_length);
    rdpq_paragraph_t *paragraph = line_layout_build(STL_DEFAULT, STL_GRAY, align, width, text, note);
    it->fits = keep(&it->line, paragraph);
    rdpq_paragraph_free(paragraph);
    return it->fits ? &it->line : NULL;
}
