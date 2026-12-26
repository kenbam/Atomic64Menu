/**
 * @file browser_search.h
 * @brief Search for a game on the whole card, or for a file in a folder
 * @ingroup menu
 *
 * A keyboard with the results below it, in the browser. Without a library, and where a file is chosen for
 * something else, it only searches the open folder.
 */

#ifndef BROWSER_SEARCH_H__
#define BROWSER_SEARCH_H__

#include <stdbool.h>
#include "menu_state.h"

bool browser_search_is_active(void);

/** @brief Start a new search. Closing it goes to `opened_from`, or shows the files again if that is the browser. */
void browser_search_open(menu_t *menu, menu_mode_t opened_from);

/** @brief Stop searching. Call it before the list of the browser changes. */
void browser_search_close(void);

/** @brief Handle the buttons. Returns false if the browser should do it, also to open the file that was found. */
bool browser_search_process(menu_t *menu);

/** @brief Path of the selected ROM to load ahead, NULL for none. The caller frees it. */
char *browser_search_get_selected_rom(menu_t *menu);

void browser_search_draw(menu_t *menu);

/** @brief Draw what the buttons do. */
void browser_search_draw_actions(void);

#endif /* BROWSER_SEARCH_H__ */
