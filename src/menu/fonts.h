/**
 * @file fonts.h
 * @brief Menu fonts
 * @ingroup menu 
 */

#ifndef FONTS_H__
#define FONTS_H__

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Font type enumeration.
 * 
 * This enumeration defines the different types of fonts that can be used
 * in the menu system.
 */
typedef enum {
    FNT_DEFAULT = 1, /**< Default font type */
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
    STL_INK = 15,    /**< Dark on light labels, the same in all themes. The numbers between are for other colors. */
} menu_font_style_t;

/**
 * @brief Initialize fonts.
 * 
 * This function initializes the fonts used in the menu system. It can load
 * custom fonts from the specified path.
 * 
 * @param custom_font_path Path to the custom font file.
 */
void fonts_init(char *custom_font_path);

/**
 * @brief Apply themed font colors to all menu styles.
 *
 * @param theme_id Theme identifier.
 */
void fonts_set_theme(int theme_id);

/** @brief Return the number of font themes. Must match ui_components_theme_count(). */
int fonts_theme_count(void);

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

/** @brief The glyphs of the default font, or NULL if only libdragon can draw it. */
const font_glyph_t *fonts_get_glyphs(void);

/** @brief Whether a texture of the default font is too large for the texture memory, so that only libdragon can draw it. */
bool fonts_loads_each_glyph(int atlas);

/** @brief A number that changes with the colors of the styles. */
int fonts_get_colors_version(void);

/** @brief Height of a line of text in pixels. */
int fonts_get_line_height(void);

#endif /* FONTS_H__ */
