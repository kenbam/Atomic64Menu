/**
 * @file fonts.h
 * @brief Menu fonts
 * @ingroup menu 
 */

#ifndef FONTS_H__
#define FONTS_H__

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

/** @brief Height of a line of text in pixels. */
int fonts_get_line_height(void);

#endif /* FONTS_H__ */
