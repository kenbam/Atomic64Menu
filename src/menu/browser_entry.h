/**
 * @file browser_entry.h
 * @brief How the files of the browser look in a list
 * @ingroup menu
 */

#ifndef BROWSER_ENTRY_H__
#define BROWSER_ENTRY_H__

#include "ui_components.h"

/** @brief If a file is a game, so that it has a title. */
bool browser_entry_is_game (const entry_t *entry);

/** @brief Find the title of a file of the open folder or playlist. Does not read the card. */
void browser_entry_get_title (menu_t *menu, entry_t *entry, char *out, size_t size);

/** @brief If library_index.h knows the game. */
bool browser_entry_is_in_library (menu_t *menu, entry_t *entry);

/** @brief Fill the row of a file, for ui_components_list_draw(). `arg` is the menu. */
void browser_entry_get_row (void *arg, int index, list_row_t *row);

#endif /* BROWSER_ENTRY_H__ */
