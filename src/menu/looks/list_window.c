/**
 * @file list_window.c
 * @brief Which rows of a list are on the screen
 * @ingroup menu
 */

#include "list_window.h"
#include "utils/utils.h"

int list_window_top (int top, int count, int selected, int visible) {
    top = selected < top + 2 ? selected - 2 : top;
    top = selected > top + visible - 3 ? selected - visible + 3 : top;
    return MAX(0, MIN(top, count - visible));
}

int list_window_lag (int visible) {
    return MAX(1, LIST_WINDOW_ROWS - visible - 2);
}

void list_window_get (float scroll, float row, float height, int count, int selected, int *first, int *last) {
    *first = MIN(selected, MAX(0, (int)((scroll + 2) / row)));
    *first = MAX(*first, selected - LIST_WINDOW_ROWS + 1);
    *last = MIN(count - 1, (int)((scroll + height - 3) / row));
    *last = MIN(MAX(*last, selected), *first + LIST_WINDOW_ROWS - 1);
}
