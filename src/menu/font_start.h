/**
 * @file font_start.h
 * @brief The fields of a font that the menu reads itself
 * @ingroup menu
 */

#ifndef FONT_START_H__
#define FONT_START_H__

#include "fonts.h"

/** The start of rdpq_font_t, which libdragon keeps to itself. font_start_check.c compares them. */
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

#endif /* FONT_START_H__ */
