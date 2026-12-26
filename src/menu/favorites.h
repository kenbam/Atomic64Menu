/**
 * @file favorites.h
 * @brief Add a game to the favorites from a list
 * @ingroup menu
 */

#ifndef FAVORITES_H__
#define FAVORITES_H__

#include <stdbool.h>

#include "menu_state.h"

/** @brief Check a ROM or a disk by its full path. Also finds one that moved, if its game ID was read before. */
bool favorites_has(const menu_t *menu, const char *path);

/** @brief Add or remove it. Shows an error if it can't be added. */
void favorites_toggle(menu_t *menu, const char *path);

#endif /* FAVORITES_H__ */
