#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "canvas.h"
#include "font_file.h"
#include "font_start.h"
#include "fonts.h"
#include "line_layout.h"
#include "menu_files.h"
#include "utils/fs.h"
#include "utils/memory.h"

#define FONT_UNPACKED_MAX   (4)     // Times the size of the file
#define MEMORY_FOR_MENU     (512 * 1024)
#define FONT_MAX_4MB        (64 * 1024)     // As much as its own font. The menu needs nearly everything else.
#define TEXTURES_MAX_4MB    (24)            // Each needs a block, too. A font of this size normally has up to 17.

typedef struct {
    color_t style[7];
} font_theme_t;

static rdpq_font_t *default_font = NULL;
static color_t colors_now[STL_INK + 1];
static const font_glyph_t *default_glyphs = NULL;
static int line_height = 0;
static int colors_version = 0;
static float default_ascent, default_height;    // Of one line, without the space to the next

static rdpq_font_t *look_fonts[FONTS_LOOK_MAX];
static const font_glyph_t *look_glyphs[FONTS_LOOK_MAX];
static int look_font_count = 0;
static float look_ascent, look_height;
static int look_line_height;

static const font_theme_t font_themes[] = {
    {
        .style = {
            RGBA32(0xFF, 0xFF, 0xFF, 0xFF), // default
            RGBA32(0x70, 0xFF, 0x70, 0xFF), // green
            RGBA32(0x70, 0xBC, 0xFF, 0xFF), // blue
            RGBA32(0xFF, 0xFF, 0x70, 0xFF), // yellow
            RGBA32(0xFF, 0x99, 0x00, 0xFF), // orange
            RGBA32(0xFF, 0x40, 0x40, 0xFF), // red
            RGBA32(0xA0, 0xA0, 0xA0, 0xFF), // gray
        },
    },
    {
        // Solarized-inspired
        .style = {
            RGBA32(0xEE, 0xE8, 0xD5, 0xFF),
            RGBA32(0x85, 0x99, 0x00, 0xFF),
            RGBA32(0x26, 0x8B, 0xD2, 0xFF),
            RGBA32(0xB5, 0x89, 0x00, 0xFF),
            RGBA32(0xCB, 0x4B, 0x16, 0xFF),
            RGBA32(0xDC, 0x32, 0x2F, 0xFF),
            RGBA32(0x93, 0xA1, 0xA1, 0xFF),
        },
    },
    {
        // Gruvbox-inspired
        .style = {
            RGBA32(0xEB, 0xDB, 0xB2, 0xFF),
            RGBA32(0xB8, 0xBB, 0x26, 0xFF),
            RGBA32(0x83, 0xA5, 0x98, 0xFF),
            RGBA32(0xFA, 0xBD, 0x2F, 0xFF),
            RGBA32(0xFE, 0x80, 0x19, 0xFF),
            RGBA32(0xFB, 0x49, 0x34, 0xFF),
            RGBA32(0xA8, 0x99, 0x84, 0xFF),
        },
    },
    {
        // CRT Green
        .style = {
            RGBA32(0x9C, 0xFF, 0x9C, 0xFF),
            RGBA32(0x57, 0xFF, 0x57, 0xFF),
            RGBA32(0x7A, 0xFF, 0x7A, 0xFF),
            RGBA32(0xD0, 0xFF, 0x7A, 0xFF),
            RGBA32(0x9C, 0xFF, 0x57, 0xFF),
            RGBA32(0xFF, 0x7A, 0x7A, 0xFF),
            RGBA32(0x66, 0xAA, 0x66, 0xFF),
        },
    },
    {
        // Retrowave
        .style = {
            RGBA32(0xFF, 0xD6, 0xF3, 0xFF),
            RGBA32(0x6E, 0xFF, 0xB8, 0xFF),
            RGBA32(0x61, 0xDA, 0xFF, 0xFF),
            RGBA32(0xFF, 0xE0, 0x66, 0xFF),
            RGBA32(0xFF, 0x9D, 0x00, 0xFF),
            RGBA32(0xFF, 0x69, 0xA8, 0xFF),
            RGBA32(0xB6, 0x9A, 0xD8, 0xFF),
        },
    },
    {
        // Nord
        .style = {
            RGBA32(0xEC, 0xEF, 0xF4, 0xFF),
            RGBA32(0xA3, 0xBE, 0x8C, 0xFF),
            RGBA32(0x81, 0xA1, 0xC1, 0xFF),
            RGBA32(0xEB, 0xCB, 0x8B, 0xFF),
            RGBA32(0xD0, 0x87, 0x70, 0xFF),
            RGBA32(0xBF, 0x61, 0x6A, 0xFF),
            RGBA32(0x9D, 0xA2, 0xAD, 0xFF),
        },
    },
    {
        // Dracula
        .style = {
            RGBA32(0xF8, 0xF8, 0xF2, 0xFF),
            RGBA32(0x50, 0xFA, 0x7B, 0xFF),
            RGBA32(0x8B, 0xE9, 0xFD, 0xFF),
            RGBA32(0xF1, 0xFA, 0x8C, 0xFF),
            RGBA32(0xFF, 0xB8, 0x6C, 0xFF),
            RGBA32(0xFF, 0x55, 0x55, 0xFF),
            RGBA32(0xBD, 0x93, 0xF9, 0xFF),
        },
    },
    {
        // Amber Terminal
        .style = {
            RGBA32(0xFF, 0xE2, 0xA8, 0xFF),
            RGBA32(0xFF, 0xC8, 0x5A, 0xFF),
            RGBA32(0xFF, 0xD9, 0x8A, 0xFF),
            RGBA32(0xFF, 0xEE, 0xA0, 0xFF),
            RGBA32(0xFF, 0xB0, 0x2E, 0xFF),
            RGBA32(0xFF, 0x7A, 0x2A, 0xFF),
            RGBA32(0xB8, 0x88, 0x44, 0xFF),
        },
    },
    {
        // Ocean Teal
        .style = {
            RGBA32(0xD2, 0xFF, 0xF3, 0xFF),
            RGBA32(0x68, 0xFF, 0xBF, 0xFF),
            RGBA32(0x6E, 0xE8, 0xFF, 0xFF),
            RGBA32(0xE8, 0xFF, 0x8A, 0xFF),
            RGBA32(0x00, 0xD5, 0xB8, 0xFF),
            RGBA32(0xFF, 0x6E, 0x7D, 0xFF),
            RGBA32(0x63, 0xA6, 0x9F, 0xFF),
        },
    },
    {
        // Monokai
        .style = {
            RGBA32(0xF8, 0xF8, 0xF2, 0xFF),
            RGBA32(0xA6, 0xE2, 0x2E, 0xFF),
            RGBA32(0x66, 0xD9, 0xEF, 0xFF),
            RGBA32(0xE6, 0xDB, 0x74, 0xFF),
            RGBA32(0xFD, 0x97, 0x1F, 0xFF),
            RGBA32(0xF9, 0x26, 0x72, 0xFF),
            RGBA32(0x8E, 0x8B, 0x7B, 0xFF),
        },
    },
    {
        // One Dark
        .style = {
            RGBA32(0xAB, 0xB2, 0xBF, 0xFF),
            RGBA32(0x98, 0xC3, 0x79, 0xFF),
            RGBA32(0x61, 0xAF, 0xEF, 0xFF),
            RGBA32(0xE5, 0xC0, 0x7B, 0xFF),
            RGBA32(0xD1, 0x9A, 0x66, 0xFF),
            RGBA32(0xE0, 0x6C, 0x75, 0xFF),
            RGBA32(0x8A, 0x8F, 0x98, 0xFF),
        },
    },
    {
        // Tokyo Night
        .style = {
            RGBA32(0xC0, 0xCA, 0xF5, 0xFF),
            RGBA32(0x9E, 0xCE, 0x6A, 0xFF),
            RGBA32(0x7A, 0xA2, 0xF7, 0xFF),
            RGBA32(0xE0, 0xAF, 0x68, 0xFF),
            RGBA32(0xFF, 0x9E, 0x64, 0xFF),
            RGBA32(0xF7, 0x76, 0x8E, 0xFF),
            RGBA32(0x7D, 0x84, 0xA4, 0xFF),
        },
    },
    {
        // Catppuccin Mocha
        .style = {
            RGBA32(0xCD, 0xD6, 0xF4, 0xFF),
            RGBA32(0xA6, 0xE3, 0xA1, 0xFF),
            RGBA32(0x89, 0xB4, 0xFA, 0xFF),
            RGBA32(0xF9, 0xE2, 0xAF, 0xFF),
            RGBA32(0xFA, 0xB3, 0x87, 0xFF),
            RGBA32(0xF3, 0x8B, 0xA8, 0xFF),
            RGBA32(0x82, 0x85, 0x98, 0xFF),
        },
    },
};

int fonts_theme_count(void) {
    return (int)(sizeof(font_themes) / sizeof(font_themes[0]));
}

void fonts_set_theme(int theme_id) {
    if (!default_font) {
        return;
    }

    int max_theme = fonts_theme_count() - 1;
    if (theme_id < 0 || theme_id > max_theme) {
        theme_id = 0;
    }

    for (int i = 0; i <= STL_GRAY; i++) {
        colors_now[i] = font_themes[theme_id].style[i];
        rdpq_font_style(default_font, i, &((rdpq_fontstyle_t){ .color = colors_now[i] }));
    }
    colors_version++;
}

// rdpq_font_load() asserts on fonts compressed by an older mkfont.
color_t fonts_get_color (int style) {
    return colors_now[style];
}

static bool font_is_supported (const char *path) {
    char head[4] = {0};
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    fread(head, 1, sizeof(head), f);
    fclose(f);
    return memcmp(head, "FNT\x0B", 4) == 0 || memcmp(head, "DCA5", 4) == 0;
}

static const font_glyph_t *find_glyphs (const rdpq_font_t *font) {
    const font_start_t *start = (const void *)font;
    if (start->version != FONT_VERSION) {
        return NULL;
    }
    // Compare a few with what libdragon says, in case the struct is different in another version of it.
    for (const char *c = "Ag0"; *c; c++) {
        rdpq_font_gmetrics_t metrics;
        int index = rdpq_font_get_glyph_index(font, *c);
        if (index < 0 || !rdpq_font_get_glyph_metrics(font, *c, &metrics)) {
            return NULL;
        }
        const font_glyph_t *glyph = &start->glyphs[index];
        if (glyph->advance != metrics.xadvance || glyph->x0 != metrics.x0 || glyph->y0 != metrics.y0 || glyph->x1 != metrics.x1 || glyph->y1 != metrics.y1) {
            return NULL;
        }
    }
    return start->glyphs;
}

/** Returns NULL with the reason in `result`. */
static rdpq_font_t *load_own_font (const char *path, font_file_result_t *result) {
    void *data;
    size_t size;
    *result = font_file_load(path, &data, &size);
    if (*result != FONT_FILE_OK) {
        return NULL;
    }
    bool is_small = size <= FONT_MAX_4MB && ((const font_start_t *)data)->num_atlases <= TEXTURES_MAX_4MB;
    if (is_memory_expanded() ? !memory_is_free(MEMORY_FOR_MENU) : !is_small) {
        free(data);
        *result = FONT_FILE_NO_MEMORY;
        return NULL;
    }
    rdpq_font_t *font = rdpq_font_load_buf(data, size);
    if (rdpq_font_get_glyph_index(font, 'A') < 0) {
        rdpq_font_free(font);
        free(data);
        *result = FONT_FILE_BAD;
        return NULL;
    }
    return font;
}

static font_file_result_t load_default_font (const char *custom_font_path) {
    char *font_path = is_memory_expanded() ? "rom:/Firple-Bold.font64" : "rom:/Firple-Bold-4MB.font64";

    font_file_result_t result = FONT_FILE_MISSING;
    default_font = custom_font_path ? load_own_font(custom_font_path, &result) : NULL;
    if (!default_font) {
        default_font = rdpq_font_load(font_path);
    }
    colors_now[STL_INK] = RGBA32(0x18, 0x18, 0x20, 0xFF);
    rdpq_font_style(default_font, STL_INK, &((rdpq_fontstyle_t){ .color = colors_now[STL_INK], .outline_color = RGBA32(0xE8, 0xE8, 0xE2, 0xFF) }));
    fonts_set_theme(0);
    default_glyphs = find_glyphs(default_font);

    rdpq_text_register_font(FNT_DEFAULT, default_font);

    int length = 3;
    rdpq_paragraph_t *lines = rdpq_paragraph_build(&(rdpq_textparms_t) { .height = 1000 }, FNT_DEFAULT, "A\nA", &length);
    line_height = abs(lines->chars[1].y - lines->chars[0].y);
    rdpq_paragraph_free(lines);
    return result;
}

const font_glyph_t *fonts_get_glyphs (int font) {
    return font == FNT_DEFAULT ? default_glyphs : look_glyphs[font - FNT_LOOK];
}

bool fonts_loads_each_glyph (int font, int atlas) {
    return !fonts_get_glyphs(font) || ((const font_start_t *)rdpq_text_get_font(font))->atlases[atlas].sprite->hslices == 0;
}

int fonts_get_colors_version (void) {
    return colors_version;
}

int fonts_get_line_height (void) {
    return line_height;
}

static void measure (int font, float *ascent, float *height, int *pitch) {
    int length = 3;
    rdpq_paragraph_t *lines = rdpq_paragraph_build(&(rdpq_textparms_t) { 0 }, font, "A\nA", &length);
    *pitch = abs(lines->chars[1].y - lines->chars[0].y);
    *ascent = -lines->bbox.y0;
    *height = lines->bbox.y1 - lines->bbox.y0 - *pitch;
    rdpq_paragraph_free(lines);
}

static size_t file_size (const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return 0;
    }
    fseek(f, 0, SEEK_END);
    size_t size = ftell(f);
    fclose(f);
    return size;
}

/** rdpq_font_load() stops the menu when the memory is full. */
static bool has_memory_for_font (const char *path) {
    return memory_is_free((file_size(path) * FONT_UNPACKED_MAX) + (16 * 1024));
}

static void free_look_fonts (void) {
    // The RSP can still be in a block of a font. This also makes it leave the memory of the block.
    rspq_wait();
    for (int i = 0; i < look_font_count; i++) {
        rdpq_text_unregister_font(FNT_LOOK + i);
        rdpq_font_free(look_fonts[i]);
    }
    look_font_count = 0;
    colors_version++;       // Nothing that was recorded with them may be used again
}

bool fonts_use (const char *const *files, int count, const color_t *colors, int color_count) {
    free_look_fonts();
    canvas_forget();
    if (!files) {
        return true;
    }
    line_layout_free();     // Only for the default font
    assertf(count <= FONTS_LOOK_MAX, "Too many fonts");
    if (!menu_files_are_there()) {
        return false;
    }
    for (int i = 0; i < count; i++) {
        char path[48];
        snprintf(path, sizeof(path), "rom:/%s.font64", files[i]);
        if (!font_is_supported(path) || !has_memory_for_font(path)) {
            free_look_fonts();
            return false;
        }
        look_fonts[i] = rdpq_font_load(path);
        for (int style = 0; style < color_count; style++) {
            rdpq_font_style(look_fonts[i], style, &((rdpq_fontstyle_t){ .color = colors[style] }));
        }
        rdpq_text_register_font(FNT_LOOK + i, look_fonts[i]);
        look_glyphs[i] = find_glyphs(look_fonts[i]);
        look_font_count = i + 1;
    }
    for (int style = 0; style < color_count; style++) {
        // Dark text is on something bright, where the black edge of this font would fill the letters.
        bool is_dark = colors[style].r + colors[style].g + colors[style].b < 384;
        rdpq_font_style(default_font, style, &((rdpq_fontstyle_t){
            .color = colors[style], .outline_color = is_dark ? RGBA32(0xF6, 0xEC, 0xCE, 0xFF) : RGBA32(0, 0, 0, 0xFF),
        }));
        if (style <= STL_INK) {
            colors_now[style] = colors[style];
        }
    }
    colors_version++;
    measure(FNT_LOOK, &look_ascent, &look_height, &look_line_height);
    int pitch;
    measure(FNT_DEFAULT, &default_ascent, &default_height, &pitch);
    return true;
}

int fonts_get_body (void) {
    return look_font_count > 0 ? FNT_LOOK : FNT_DEFAULT;
}

static struct {
    rdpq_textparms_t parms;     // The builder of libdragon keeps the address
    int font;
    bool as_default;            // At the lines of the default font
    int16_t column[2];          // The tab stop for the next column, and the end of the list
} building;

static const uint8_t *page_styles = NULL;

const uint8_t *fonts_set_page_styles (const uint8_t *styles) {
    const uint8_t *before = page_styles;
    page_styles = styles;
    return before;
}

int fonts_page_style (int style) {
    return page_styles && style < FONTS_PAGE_STYLES ? page_styles[style] : style;
}

void fonts_begin_font (int font, const rdpq_textparms_t *parms) {
    building.parms = *parms;
    building.font = font;
    building.as_default = false;
    rdpq_paragraph_builder_begin(&building.parms, font, NULL);
}

void fonts_begin (const rdpq_textparms_t *parms) {
    building.parms = *parms;
    building.font = fonts_get_body();
    building.as_default = building.font != FNT_DEFAULT;
    if (building.as_default) {
        building.parms.line_spacing += line_height - look_line_height;
        if (building.parms.height && look_height > default_height) {
            // A line that is too high is left out.
            building.parms.height += ceilf(look_height - default_height) + 1;
        }
    }
    rdpq_paragraph_builder_begin(&building.parms, building.font, NULL);
}

static uint32_t next_character (const char **text, const char *end) {
    uint8_t first = *(*text)++;
    int more = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
    uint32_t character = more ? first & (0x3F >> more) : first;
    while (more-- > 0 && *text < end) {
        character = (character << 6) | (*(*text)++ & 0x3F);
    }
    return character;
}

void fonts_add (int style, const char *text, int length) {
    style = fonts_page_style(style);
    rdpq_paragraph_builder_style(style);
    if (building.font == FNT_DEFAULT) {
        rdpq_paragraph_builder_span(text, length);
        return;
    }
    // Letters that the font doesn't have come from the default one.
    const rdpq_font_t *font = rdpq_text_get_font(building.font);
    const char *end = text + length;
    const char *start = text;
    bool missing = false;
    while (text < end) {
        const char *at = text;
        uint32_t character = next_character(&text, end);
        bool is_missing = character > ' ' && rdpq_font_get_glyph_index(font, character) < 0;
        if (character > ' ' && is_missing != missing) {
            rdpq_paragraph_builder_span(start, at - start);
            start = at;
            missing = is_missing;
            rdpq_paragraph_builder_font(missing ? FNT_DEFAULT : building.font);
            rdpq_paragraph_builder_style(style);
        }
    }
    rdpq_paragraph_builder_span(start, end - start);
    if (missing) {
        rdpq_paragraph_builder_font(building.font);
        rdpq_paragraph_builder_style(style);
    }
}

rdpq_paragraph_t *fonts_end (void) {
    rdpq_paragraph_t *text = rdpq_paragraph_builder_end();
    if (building.as_default) {
        // As if the font was as high as the default one
        int down = lroundf(default_ascent - look_ascent);
        if (building.parms.height) {
            for (int i = 0; i < text->nchars; i++) {
                text->chars[i].y += down;
            }
            text->bbox.y1 += default_height - look_height;
        } else {
            text->bbox.y0 -= default_ascent - look_ascent;
            text->bbox.y1 += (default_height - default_ascent) - (look_height - look_ascent);
        }
    }
    return text;
}

static int hex (char c) {
    return c >= '0' && c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
}

/** Texts for the default font have columns that are made with spaces, which only fit letters of the same width. */
static void add_columns (int style, const char *line, const char *text, int length) {
    const char *end = text + length;
    while (text < end) {
        const char *spaces = text;
        while (spaces < end && !(spaces > line && spaces[0] == ' ' && spaces + 1 < end && spaces[1] == ' ')) {
            spaces++;
        }
        fonts_add(style, text, spaces - text);
        for (text = spaces; text < end && *text == ' ';) {
            text++;
        }
        if (spaces < end && text < end) {
            building.column[0] = (text - line) * FONT_CHAR_WIDTH;
            fonts_add(style, "\t", 1);
        }
    }
}

rdpq_paragraph_t *fonts_build (const rdpq_textparms_t *parms, const char *text, int length) {
    if (fonts_get_body() == FNT_DEFAULT) {
        return rdpq_paragraph_build(parms, FNT_DEFAULT, text, &length);
    }
    fonts_begin(parms);
    if (parms->align == ALIGN_LEFT && !parms->tabstops) {
        building.parms.tabstops = building.column;
    }
    const char *end = text + length;
    const char *line = text;
    int style = parms->style_id;
    while (text < end) {
        const char *start = text;
        while (text < end && *text != '^' && *text != '$' && *text != '\n') {
            text++;
        }
        if (building.parms.tabstops == building.column) {
            add_columns(style, line, start, text - start);
        } else {
            fonts_add(style, start, text - start);
        }
        if (text >= end) {
            break;
        }
        if (*text == '\n') {
            rdpq_paragraph_builder_newline();
            line = ++text;
        } else if (text + 1 < end && text[1] == *text) {
            fonts_add(style, text, 1);
            text += 2;
        } else {
            style = *text == '^' && text + 2 < end ? (hex(text[1]) << 4) | hex(text[2]) : style;
            text += 3;
        }
    }
    return fonts_end();
}

float fonts_get_width (const char *text) {
    const char *end = text + strlen(text);
    const rdpq_font_t *font = look_font_count > 0 ? look_fonts[0] : NULL;
    float width = 0;
    while (text < end) {
        uint32_t character = next_character(&text, end);
        rdpq_font_gmetrics_t metrics;
        width += font && rdpq_font_get_glyph_metrics(font, character, &metrics) ? metrics.xadvance : FONT_CHAR_WIDTH;
    }
    return width;
}


const char *fonts_init (const char *custom_font_path) {
    switch (load_default_font(custom_font_path)) {
        case FONT_FILE_UNREADABLE: return "Your font menu/custom.font64\ncan't be read.\n\nCopy it to the SD card again.\n\nThe menu uses its own.";
        case FONT_FILE_BAD: return "Your font menu/custom.font64\ncan't be used.\n\nIt may be damaged, or made with\nanother version of mkfont.\n\nThe menu uses its own.";
        case FONT_FILE_NO_MEMORY: return "There is not enough memory for your\nfont menu/custom.font64.\n\nThe menu uses its own.";
        default: return NULL;
    }
}
