/**
 * @file font_start_check.c
 * @brief Stops the build when libdragon changes its fonts
 * @ingroup menu
 */

#include "font_start.h"
#include "rdpq_font_internal.h"

#define SAME(a, b) _Static_assert(a == b, "The fonts of libdragon have changed, see font_start.h")

SAME(offsetof(font_start_t, version), offsetof(rdpq_font_t, version));
SAME(offsetof(font_start_t, glyphs), offsetof(rdpq_font_t, glyphs));
SAME(offsetof(font_start_t, atlases), offsetof(rdpq_font_t, atlases));
SAME(sizeof(*((font_start_t *)0)->atlases), sizeof(atlas_t));
SAME(offsetof(__typeof__(*((font_start_t *)0)->atlases), sprite), offsetof(atlas_t, sprite));
SAME(sizeof(font_glyph_t), sizeof(glyph_t));
SAME(offsetof(font_glyph_t, advance), offsetof(glyph_t, xadvance));
SAME(offsetof(font_glyph_t, x0), offsetof(glyph_t, xoff));
SAME(offsetof(font_glyph_t, y0), offsetof(glyph_t, yoff));
SAME(offsetof(font_glyph_t, x1), offsetof(glyph_t, xoff2));
SAME(offsetof(font_glyph_t, y1), offsetof(glyph_t, yoff2));
SAME(offsetof(font_glyph_t, s), offsetof(glyph_t, s));
SAME(offsetof(font_glyph_t, t), offsetof(glyph_t, t));
