/**
 * @file browser_history.h
 * @brief Folders that were shown before, so that going back does not read the card
 * @ingroup menu
 */

#ifndef BROWSER_HISTORY_H__
#define BROWSER_HISTORY_H__

#include <stdbool.h>
#include <stdint.h>

#include "menu_state.h"

/** @brief The list of a folder and the position in it */
typedef struct {
    entry_t *list;
    name_block_t *names;
    int32_t entries;
    int32_t selected;
    browser_sort_t sort_mode;
} browser_screen_t;

void browser_screen_free (browser_screen_t *screen);

/** @brief Keep a list with at least one entry. Takes ownership, and may drop others to stay in budget. */
void browser_history_put (const char *path, browser_screen_t screen);

/** @brief Get the list of a folder back, and ownership of it. Returns false if it was not kept. */
bool browser_history_take (const char *path, browser_screen_t *screen);

/** @brief Returns true if the list of a folder was kept. */
bool browser_history_has (const char *path);

/** @brief Forget everything. Call it when files on the card may have changed, or after an error. */
void browser_history_clear (void);

#endif
