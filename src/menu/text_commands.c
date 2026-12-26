/**
 * @file text_commands.c
 * @brief Commands for the RDP that draw characters
 * @ingroup menu
 */

#include "text_commands.h"
#include "utils/memory.h"

#define SETUPS_MAX      (128)
#define SETUPS_FREE     (32)            // For one frame
#define SETUP_RESERVE   (96 * 1024)     // Far more than a block for a texture needs
#define OFF_SCREEN      (1000)

static struct {
    uint32_t key;
    rspq_block_t *block;
} setups[SETUPS_MAX];
static int setup_count = 0;
static int setup_colors = 0;

static void free_block (void *block) {
    rspq_block_free(block);
}

void text_commands_start_frame (void) {
    if (setup_colors != fonts_get_colors_version() || setup_count > SETUPS_MAX - SETUPS_FREE) {
        while (setup_count > 0) {
            rdpq_call_deferred(free_block, setups[--setup_count].block);
        }
        setup_colors = fonts_get_colors_version();
    }
}

rspq_block_t *text_commands_get_setup (int font, int atlas, int style, int glyph) {
    uint32_t key = (font << 16) | (atlas << 8) | style;
    for (int i = 0; i < setup_count; i++) {
        if (setups[i].key == key) {
            return setups[i].block;
        }
    }
    if (setup_count == SETUPS_MAX || !memory_is_free(SETUP_RESERVE) || fonts_loads_each_glyph(font, atlas)) {
        return NULL;
    }
    // libdragon only does this together with a character, so draw one that is not visible.
    rdpq_paragraph_char_t one[2] = { { .font_id = font, .atlas_id = atlas, .style_id = style, .x = OFF_SCREEN, .y = OFF_SCREEN, .glyph = glyph } };
    rspq_block_begin();
    if (font != FNT_DEFAULT) {
        // The fonts of the looks lose all letters if something blended was drawn just before. Another mode in between helps.
        rdpq_set_mode_fill(RGBA32(0, 0, 0, 255));
    }
    rdpq_font_render_paragraph(rdpq_text_get_font(font), one, 0, 0);
    setups[setup_count].key = key;
    setups[setup_count].block = rspq_block_end();
    return setups[setup_count++].block;
}
