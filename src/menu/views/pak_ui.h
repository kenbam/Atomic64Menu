/**
 * @file pak_ui.h
 * @brief What the Controller Pak screens have in common
 * @ingroup view
 */

#ifndef PAK_UI_H__
#define PAK_UI_H__

#include <stdbool.h>
#include <stddef.h>

#include "../pak_image.h"
#include "../pak_io.h"
#include "../ui_components.h"

/** @brief Rows that fit below the heading and the status line. */
#define PAK_UI_ROWS     (16)

/** @brief What is in a controller. */
typedef enum {
    PAK_SLOT_READING,
    PAK_SLOT_NO_CONTROLLER,
    PAK_SLOT_EMPTY,
    PAK_SLOT_RUMBLE_PAK,
    PAK_SLOT_OTHER,
    PAK_SLOT_UNREADABLE,
    PAK_SLOT_DAMAGED,           /**< Games can't use it */
    PAK_SLOT_VIRTUAL,           /**< It holds a virtual pak */
    PAK_SLOT_READY,
} pak_slot_state_t;

/** @brief Reads the list of saves of a pak, a page in each frame so that the menu stays smooth. */
typedef struct {
    int port;
    pak_slot_state_t state;
    int page;
    int errors;
    uint8_t *header;            /**< Memory for the largest one, only while a screen needs it */
    pak_contents_t contents;
} pak_reader_t;

/** @brief The reader that the screens share. */
pak_reader_t *pak_ui_reader (void);

/** @brief Start again with a controller. */
void pak_ui_reader_start (int port);

/** @brief Free the memory. Call it when the screen is left. */
void pak_ui_reader_end (void);

/** @brief Select the next or previous controller. */
void pak_ui_reader_move (int direction);

/** @brief Do some work. Call once in each frame. */
void pak_ui_reader_poll (void);

/** @brief Get a line about the selected controller, such as "4 saves, 36 of 123 pages free". */
void pak_ui_reader_describe (char *out, size_t out_len, menu_font_style_t *style);

/** @brief Fill in the two columns of a row. */
typedef void (*pak_ui_row_t) (int index, char *left, size_t left_size, char *right, size_t right_size);

/** @brief Draw a list with a selected row, or -1 for none. */
void pak_ui_list_draw (int count, int selected, pak_ui_row_t row);

/** @brief Draw the saves on a pak. */
void pak_ui_contents_draw (const pak_contents_t *contents, int selected);

/** @brief Move the selection with up and down. */
void pak_ui_list_move (menu_t *menu, int count, int *selected);

/** @brief Draw a progress bar over the background. For pak_progress_t. */
void pak_ui_progress (float progress, const char *message);

/** @brief Get "1 save" or "4 saves". */
const char *pak_ui_count_saves (int count);

/** @brief Get the part of a path that a person needs to find the file. */
const char *pak_ui_short_path (const char *path);

#endif
