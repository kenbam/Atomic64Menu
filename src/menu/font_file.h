/**
 * @file font_file.h
 * @brief Read a font that the player made
 * @ingroup menu
 */

#ifndef FONT_FILE_H__
#define FONT_FILE_H__

#include <stddef.h>

typedef enum {
    FONT_FILE_OK,
    FONT_FILE_MISSING,
    FONT_FILE_UNREADABLE,       /**< The card gave an error */
    FONT_FILE_BAD,              /**< Damaged, or made by a mkfont of another libdragon */
    FONT_FILE_NO_MEMORY,
} font_file_result_t;

/**
 * @brief Read and unpack a font, and check all that libdragon trusts. It stops the menu when something is wrong.
 *
 * @param data Memory for rdpq_font_load_buf(), to free later. Only set with FONT_FILE_OK.
 */
font_file_result_t font_file_load (const char *path, void **data, size_t *size);

#endif /* FONT_FILE_H__ */
