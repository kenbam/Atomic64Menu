/**
 * @file list_window.h
 * @brief Which rows of a list are on the screen
 * @ingroup menu
 */

#ifndef LIST_WINDOW_H__
#define LIST_WINDOW_H__

#define LIST_WINDOW_ROWS    (24)        // The most that list_window_get() returns

/** @brief The first row to scroll to, so that two rows above and below the selected one are visible. */
int list_window_top (int top, int count, int selected, int visible);

/** @brief How many rows the scrolling may be behind before it has to jump. */
int list_window_lag (int visible);

/** @brief The rows to draw at a scroll position in pixels. The selected one is always one of them. */
void list_window_get (float scroll, float row, float height, int count, int selected, int *first, int *last);

#endif /* LIST_WINDOW_H__ */
