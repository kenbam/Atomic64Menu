/**
 * @file browser_grid.h
 * @brief Grid view of the file browser.
 * @ingroup menu
 *
 * Provides an experimental boxart grid layout for playlists.
 * The grid can be enabled per-playlist via the #EXTGRID directive
 * or toggled at runtime with the view-toggle button.
 */

#ifndef BROWSER_GRID_H__
#define BROWSER_GRID_H__

#include <stdbool.h>
#include <stddef.h>
#include "menu_state.h"

struct component_boxart;

/**
 * @brief Load covers for about 10 ms.
 *
 * The page on the screen comes first, then the next one in the direction of
 * the last movement.
 *
 * @param menu        Pointer to the menu structure.
 * @param defer_work  If true, skip SD I/O this frame.
 * @return true if there is more to load
 */
bool browser_grid_prepare(menu_t *menu, bool defer_work);

/**
 * @brief Draw the grid view.
 *
 * Renders the boxart grid, selection highlight, header caption
 * and page indicator.  Falls back to the file list when the
 * entry count is zero.
 *
 * @param menu  Pointer to the menu structure.
 */
void browser_grid_draw(menu_t *menu);

/**
 * @brief Draw one cover.
 *
 * @param cover   Image from the cover pack, or NULL.
 * @param boxart  Used without a cover, may be NULL.
 * @param name    Shown when there is no image, with ^ and $ escaped.
 */
void browser_grid_draw_tile(surface_t *cover, struct component_boxart *boxart, const char *name, int x0, int y0, int width, int height, bool selected);

/** @brief Free an image from the cover pack once the last frame is drawn. May be NULL. */
void browser_grid_cover_free(surface_t *cover);

/** @brief Check whether there are games to show as covers here. */
bool browser_grid_is_available(menu_t *menu);

/**
 * @brief Check whether the entries are shown as covers.
 *
 * True if the user turned the grid on, or the open playlist asks for it, and there are games here.
 */
bool browser_grid_is_enabled(menu_t *menu);

/** @brief Switch between grid and list. Saves the choice, unless the playlist asked for one of them. */
void browser_grid_toggle(menu_t *menu);

/** @brief Let the cover of the selected game move to its page. Call it before that page opens. */
void browser_grid_leave_to_game(menu_t *menu);

/** @brief Free all covers. */
void browser_grid_clear(void);

/** @brief Free the covers of one list. Call it before the list is freed or sorted. */
void browser_grid_forget(const entry_t *list);

/**
 * @brief Format an entry name for grid display.
 *
 * Strips the file extension, replaces underscores with spaces,
 * collapses consecutive spaces and escapes ^ and $ for the text renderer.
 *
 * @param name         Original file name.
 * @param buffer       Output buffer.
 * @param buffer_size  Size of @p buffer.
 * @return Pointer to @p buffer, or "" on invalid input.
 */
const char *browser_grid_display_name(const char *name, char *buffer, size_t buffer_size);

/** @brief Set what the open playlist asks for: 0 = list, 1 = grid, -1 = nothing. */
void browser_grid_set_playlist_mode(int mode);

#endif /* BROWSER_GRID_H__ */
