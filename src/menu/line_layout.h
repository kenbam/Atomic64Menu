/**
 * @file line_layout.h
 * @brief Where the characters of a line of text go
 *
 * Working that out takes longer than drawing the line. Most lines stay the same while a list moves,
 * so the last ones are kept.
 *
 * @ingroup menu
 */

#ifndef LINE_LAYOUT_H__
#define LINE_LAYOUT_H__

#include <libdragon.h>

#define LINE_LAYOUTS        (48)        /**< @brief So many of the last lines stay valid. */
#define LINE_CHARS_MAX      (96)
#define LINE_GROUPS_MAX     (8)

typedef struct {
    int16_t x;
    int16_t glyph;
} line_char_t;

/** @brief Characters that follow each other and have the same texture. */
typedef struct {
    uint8_t atlas;
    bool is_note;
    uint8_t count;
} line_group_t;

typedef struct {
    int16_t y;                          /**< Of all characters */
    bool needs_libdragon;               /**< For a texture that text_batch_put can't draw */
    int16_t count;
    int16_t group_count;
    line_group_t groups[LINE_GROUPS_MAX];
    line_char_t chars[LINE_CHARS_MAX];
} line_layout_t;

/**
 * @brief Lay out one line of text with libdragon. What does not fit ends with "…".
 *
 * @param note  Text behind it, or NULL
 * @return To free with rdpq_paragraph_free
 */
rdpq_paragraph_t *line_layout_build (int style, int note_style, rdpq_align_t align, int width, const char *text, const char *note);

/** @brief The same from the last lines, or NULL if the text is too long to keep it, or without memory. */
const line_layout_t *line_layout_get (rdpq_align_t align, int width, const char *text, const char *note);

/** @brief Free what line_layout_get keeps. Not while text is drawn. */
void line_layout_free (void);

#endif /* LINE_LAYOUT_H__ */
