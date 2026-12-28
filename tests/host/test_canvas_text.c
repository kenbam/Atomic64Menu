/* Text that libdragon has to draw: every character once, sorted by texture, also when malloc() has nothing left. */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_COMMANDS_H__
#define STRIPS_H__
#define REMOTE_H__
#include "libdragon.h"
#include "surface.h"

#define assertf(condition, ...)         assert(condition)

typedef struct { uint8_t r, g, b, a; } color_t;
typedef struct rspq_block_s { int unused; } rspq_block_t;
typedef int rdpq_align_t;
typedef struct { int style_id, width, height; bool disable_aa_fix; } rdpq_textparms_t;
typedef struct { int s0, t0, width, height; float scale_x, scale_y; } rdpq_blitparms_t;
typedef struct rdpq_font_s rdpq_font_t;
typedef union { struct { uint32_t position : 8, style_id : 8, atlas_id : 8, font_id : 8; int16_t x, y, glyph, rest; }; uint32_t sort_key; } rdpq_paragraph_char_t;
typedef struct { int nchars, flags; float x0, y0; struct { float x0, y0, x1, y1; } bbox; rdpq_paragraph_char_t chars[]; } rdpq_paragraph_t;
typedef struct { rspq_block_t *setup; void *commands; int size; } text_run_t;
typedef struct { uint32_t w[4]; } text_command_t;
enum { RDPQ_COMBINER_FLAT, RDPQ_COMBINER_TEX, RDPQ_BLENDER_MULTIPLY, FILTER_BILINEAR, RDPQ_PARAGRAPH_FLAG_ANTIALIAS_FIX };

// What the rest of canvas.c needs to compile. The linker leaves it out, see run.sh.
static surface_t surface_make (void *buffer, tex_format_t format, uint32_t width, uint32_t height, uint32_t stride);
static void rspq_block_free (rspq_block_t *block);

#define rdpq_set_mode_standard()        ((void)0)
#define rdpq_set_scissor(...)           ((void)0)
#define rdpq_text_printn(...)           ((void)0)
#define rspq_block_begin()              ((void)0)
#define rspq_block_end()                (NULL)
#define rspq_block_run(...)             ((void)0)
#define rdpq_get_attached()             ((surface_t *)NULL)
#define rdpq_attach(...)                ((void)0)
#define rdpq_exec(...)                  ((void)0)
#define rdpq_sync_pipe()                ((void)0)
#define rdpq_sync_tile()                ((void)0)
#define rdpq_sync_load()                ((void)0)
#define text_commands_get_setup(...)    (NULL)
#define text_commands_put(...)          ((void)0)
#define memory_is_free(bytes)           (false)
#define TICKS_PER_SECOND                (46875000)

#define CHARS_MAX   (1024)
static rdpq_paragraph_char_t drawn_chars[CHARS_MAX + 1];
static int drawn_count;

static void rdpq_paragraph_render (const rdpq_paragraph_t *text, float x, float y) {
    assert(text->nchars > 0 && drawn_count + text->nchars <= CHARS_MAX);
    assert(text->chars[text->nchars].font_id == 0);     // Where libdragon stops
    memcpy(&drawn_chars[drawn_count], text->chars, text->nchars * sizeof(text->chars[0]));
    drawn_count += text->nchars;
}

static bool no_memory;
static void *limited_calloc (size_t count, size_t size) { return no_memory ? NULL : calloc(count, size); }
#define calloc limited_calloc

#define MEMORY_H__
#include "canvas.c"

const font_glyph_t *fonts_get_glyphs (int font) { return NULL; }

static uint32_t random_number (void) {
    static uint32_t state = 1;
    state = state * 1103515245 + 12345;
    return state >> 16;
}

static void check_text (int chars, int keys) {
    for (int i = 0, key = 0; i < chars; i++) {
        rdpq_paragraph_char_t c = { .font_id = 1 + random_number() % 2, .atlas_id = random_number() % keys, .x = i, .glyph = random_number() % 90 };
        key = find_key(c.sort_key, key);
        batch.keys[key].count++;
        batch.chars[batch.count++] = c;
    }
    drawn_count = 0;
    draw_paragraphs();
    assert(drawn_count == chars && batch.count == 0 && batch.key_count == 0);
    for (int i = 1; i < chars; i++) {
        uint32_t last = drawn_chars[i - 1].sort_key >> 8, key = drawn_chars[i].sort_key >> 8;
        assert(last < key || (last == key && drawn_chars[i - 1].x < drawn_chars[i].x));
    }
}

int main (void) {
    no_memory = true;
    static const int counts[] = { 1, 2, 127, 128, 129, 256, 300, CHARS_MAX };
    for (int i = 0; i < (int)(sizeof(counts) / sizeof(counts[0])); i++) {
        check_text(counts[i], 1);
        check_text(counts[i], 7);
    }
    check_text(CHARS_MAX, 100);
    return 0;
}
