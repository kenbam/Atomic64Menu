/**
 * @file menu_files.h
 * @brief Whether the files in the ROM of the menu ("rom:/") can still be read
 * @ingroup menu
 *
 * A game is loaded over the ROM of the menu. After that, or after a load that failed halfway, the file
 * system finds parts of the game in place of its files.
 */

#ifndef MENU_FILES_H__
#define MENU_FILES_H__

#include <stdbool.h>

/** @brief Remember what the ROM looks like. Call it once at the start. */
void menu_files_init (void);

/** @brief Call it before everything that opens a file on "rom:/" after the start of the menu. */
bool menu_files_are_there (void);

#endif
