/**
 * @file pak_file.h
 * @brief A Controller Pak file, and putting it on a real pak
 * @ingroup view
 */

#ifndef PAK_FILE_H__
#define PAK_FILE_H__

#include <stdbool.h>

#include "../menu_state.h"

/** @brief Check if a file name is one of a whole pak. */
bool pak_file_is_pak (const char *name);

/** @brief Check if a file name is one of a single save. */
bool pak_file_is_note (const char *name);

/**
 * @brief Show a file.
 *
 * @param path The file. Its extension says what is in it.
 * @param title Shown on the screen. NULL makes one from the name of the file.
 * @param return_mode Where to go back to.
 */
void pak_file_open (menu_t *menu, const char *path, const char *title, menu_mode_t return_mode);

#endif
