#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "fonts.h"
#include "utils/fs.h"

typedef struct {
    color_t style[7];
} font_theme_t;

/** The start of rdpq_font_t, which libdragon keeps to itself. */
typedef struct {
    char magic[3];
    uint8_t version;
    uint32_t type;
    int32_t metrics[5];
    uint16_t ellipsis[4];
    uint32_t num_ranges, num_glyphs, num_atlases, num_kerning, num_styles;
    struct {
        color_t color, outline_color;
        void *custom, *custom_arg;
    } style;
    void *ranges, *sparse_range;
    const font_glyph_t *glyphs;
    void *kerning_ranges;
    const struct {
        const sprite_t *sprite;
        uint32_t size;
        rspq_block_t *upload;
    } *atlases;
} font_start_t;

#define FONT_VERSION    (11)

static rdpq_font_t *default_font = NULL;
static const font_glyph_t *default_glyphs = NULL;
static int line_height = 0;
static int colors_version = 0;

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
        rdpq_font_style(default_font, i, &((rdpq_fontstyle_t){ .color = font_themes[theme_id].style[i] }));
    }
    colors_version++;
}

// rdpq_font_load() asserts on fonts compressed by an older mkfont.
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

static void load_default_font (char *custom_font_path) {
    char *font_path = is_memory_expanded() ? "rom:/Firple-Bold.font64" : "rom:/Firple-Bold-4MB.font64";

    if (custom_font_path && font_is_supported(custom_font_path)) {
        font_path = custom_font_path;
    }

    default_font = rdpq_font_load(font_path);
    rdpq_font_style(default_font, STL_INK, &((rdpq_fontstyle_t){ .color = RGBA32(0x18, 0x18, 0x20, 0xFF) }));
    fonts_set_theme(0);
    default_glyphs = find_glyphs(default_font);

    rdpq_text_register_font(FNT_DEFAULT, default_font);

    int length = 3;
    rdpq_paragraph_t *lines = rdpq_paragraph_build(&(rdpq_textparms_t) { .height = 1000 }, FNT_DEFAULT, "A\nA", &length);
    line_height = abs(lines->chars[1].y - lines->chars[0].y);
    rdpq_paragraph_free(lines);
}

const font_glyph_t *fonts_get_glyphs (void) {
    return default_glyphs;
}

bool fonts_loads_each_glyph (int atlas) {
    return !default_glyphs || ((const font_start_t *)default_font)->atlases[atlas].sprite->hslices == 0;
}

int fonts_get_colors_version (void) {
    return colors_version;
}

int fonts_get_line_height (void) {
    return line_height;
}


void fonts_init (char *custom_font_path) {
    load_default_font(custom_font_path);
}
