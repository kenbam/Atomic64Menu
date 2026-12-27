/**
 * @file text_commands.h
 * @brief Commands for the RDP that draw characters
 *
 * Putting them together takes a fraction of the time that libdragon needs.
 *
 * @ingroup menu
 */

#ifndef TEXT_COMMANDS_H__
#define TEXT_COMMANDS_H__

#include <libdragon.h>

#include "fonts.h"

/** @brief Draws one character. */
typedef struct {
    uint32_t w[4];
} text_command_t;

/** @brief Characters with the same texture and color. */
typedef struct {
    rspq_block_t *setup;        /**< To run first */
    text_command_t *commands;   /**< For rdpq_exec */
    int size;
} text_run_t;

/**
 * @brief The block that loads a texture of a font and sets a color. It is recorded once and kept.
 *
 * Don't call it while a block is recorded.
 *
 * @param glyph Any with this texture
 * @return NULL without memory, or if only libdragon can draw it
 */
rspq_block_t *text_commands_get_setup (int font, int atlas, int style, int glyph);

/** @brief Forget blocks with old colors. Call it when all runs were sent, before the next frame. */
void text_commands_start_frame (void);

#define TEXT_NO_COMMAND         (0xC0000000)
#define TEXT_RECTANGLE          (0xE4000000)
#define TEXT_ONE_TO_ONE         (0x04000400)    // A texel for each pixel

/** @brief Draw a glyph at a place. `out` must be aligned to 16 bytes, and has to be written back from the cache. */
static inline void text_commands_put (text_command_t *out, const font_glyph_t *glyph, int x, int y) {
    _Static_assert(sizeof(text_command_t) == 16, "This is the size of a cache line");
    // All of it gets written, so the CPU doesn't have to read it first.
    const int create_dirty_exclusive = 0x0D;
    asm volatile ("cache %0, (%1)" : : "i" (create_dirty_exclusive), "r" (out) : "memory");
    int x1 = x + glyph->x1, y1 = y + glyph->y1;
    x += glyph->x0;
    y += glyph->y0;
    // The RDP has no negative coordinates.
    int x0 = x > 0 ? x : 0, y0 = y > 0 ? y : 0;
    if (x0 >= x1 || y0 >= y1 || x1 > 1023 || y1 > 1023) {
        out->w[0] = out->w[2] = TEXT_NO_COMMAND;
        out->w[1] = out->w[3] = 0;
        return;
    }
    out->w[0] = TEXT_RECTANGLE | (x1 << 14) | (y1 << 2);
    out->w[1] = (glyph->tile << 24) | (x0 << 14) | (y0 << 2);
    out->w[2] = ((glyph->s + x0 - x) << 21) | ((glyph->t + y0 - y) << 5);
    out->w[3] = TEXT_ONE_TO_ONE;
}

#endif /* TEXT_COMMANDS_H__ */
