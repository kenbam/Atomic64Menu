/**
 * @file fonts.h
 * @brief Menu fonts
 * @ingroup menu 
 */

#ifndef FONTS_H__
#define FONTS_H__

#include <stdbool.h>
#include <stdint.h>

#include <libdragon.h>

/**
 * @brief Font type enumeration.
 * 
 * This enumeration defines the different types of fonts that can be used
 * in the menu system.
 */
typedef enum {
    FNT_DEFAULT = 1, /**< Default font type */
    FNT_LOOK = 2,    /**< First font of the active look, see look.h */
} menu_font_type_t;

/**
 * @brief Font style enumeration.
 * 
 * This enumeration defines the different styles of fonts that can be used
 * in the menu system.
 */
typedef enum {
    STL_DEFAULT = 0, /**< Default font style */
    STL_GREEN,       /**< Green font style */
    STL_BLUE,        /**< Blue font style */
    STL_YELLOW,      /**< Yellow font style */
    STL_ORANGE,      /**< Orange font style */
    STL_RED,         /**< Red font style */
    STL_GRAY,        /**< Gray font style */
    STL_DARK,        /**< Dark text on something bright. Only looks have it, and more colors after it. */
    STL_INK = 15,    /**< Dark on light labels, the same in all themes. The numbers between are for other colors. */
} menu_font_style_t;

/**
 * @brief Initialize fonts.
 * 
 * This function initializes the fonts used in the menu system. It can load
 * custom fonts from the specified path.
 * 
 * @param custom_font_path Path to the custom font file, or NULL for none.
 * @return A message for the player if the custom font can't be used, or NULL.
 */
const char *fonts_init(const char *custom_font_path);

/**
 * @brief Apply themed font colors to all menu styles.
 *
 * @param theme_id Theme identifier.
 */
void fonts_set_theme(int theme_id);

/** @brief The color that a style has now, for things next to text. */
color_t fonts_get_color(int style);

/** @brief Return the number of font themes. Must match ui_components_theme_count(). */
int fonts_theme_count(void);

#define FONTS_LOOK_MAX      (5)

/**
 * @brief Use other fonts: `files` is NULL to go back to the default one.
 *
 * All text of the menu gets the first of them, at the line height of the default font. Letters that
 * it doesn't have come from the default font. Text that is laid out has to be laid out again.
 *
 * @param files Names in the ROM file system without the extension, up to FONTS_LOOK_MAX.
 * @param colors One for each style, starting with menu_font_style_t.
 * @return false if they can't be loaded. Then the menu has the default font.
 */
bool fonts_use(const char *const *files, int count, const color_t *colors, int color_count);

/** @brief The font for text: FNT_DEFAULT, or FNT_LOOK while a look has fonts. */
int fonts_get_body(void);

/**
 * @brief Lay out text in the menu's font, as rdpq_paragraph_builder_begin and the others do.
 *
 * Between fonts_begin and fonts_end call only fonts_add and rdpq_paragraph_builder_newline.
 */
void fonts_begin(const rdpq_textparms_t *parms);
void fonts_add(int style, const char *text, int length);
rdpq_paragraph_t *fonts_end(void);

#define FONTS_PAGE_STYLES   (STL_GRAY + 1)

/**
 * @brief For pages of a look that are bright: use these styles in place of the normal ones.
 *
 * @param styles One for each of the FONTS_PAGE_STYLES normal styles, all of them above STL_GRAY, or NULL to stop.
 * @return What it was before.
 */
const uint8_t *fonts_set_page_styles(const uint8_t *styles);

/** @brief The style to use for text that is noted down now. */
int fonts_page_style(int style);

/** @brief As fonts_begin, with one of the other fonts of a look, and its own line height. */
void fonts_begin_font(int font, const rdpq_textparms_t *parms);

/** @brief As rdpq_paragraph_build with the menu's font. */
rdpq_paragraph_t *fonts_build(const rdpq_textparms_t *parms, const char *text, int length);

/** @brief Width of a line of text in the menu's font, in pixels. */
float fonts_get_width(const char *text);

/** @brief All characters of the default font are as wide, a bit less than this. */
#define FONT_CHAR_WIDTH     (9.2f)

/** @brief What libdragon knows about a glyph. The pixels are relative to where the character is. */
typedef struct {
    uint8_t advance;
    int8_t x0, y0, x1, y1;
    uint8_t s, t;               /**< In the texture */
    uint8_t atlas : 6;
    uint8_t tile : 2;
} font_glyph_t;

/** @brief The glyphs of a font, or NULL if only libdragon can draw it. */
const font_glyph_t *fonts_get_glyphs(int font);

/** @brief Whether a texture of a font is too large for the texture memory, so that only libdragon can draw it. */
bool fonts_loads_each_glyph(int font, int atlas);

/** @brief A number that changes with the colors of the styles and with the fonts of the look. */
int fonts_get_colors_version(void);

/** @brief Height of a line of text in pixels. */
int fonts_get_line_height(void);

#endif /* FONTS_H__ */
