// The rows of a list in a look, while the scrolling is behind the selection.
#include <assert.h>
#include <stdio.h>
#include "looks/list_window.c"

#define ROW     (24)
#define HEIGHT  (366)
#define VISIBLE (HEIGHT / ROW)

static void check (float scroll, int count, int selected) {
    int first, last;
    list_window_get(scroll, ROW, HEIGHT, count, selected, &first, &last);
    assert(first >= 0 && last < count);
    assert(first <= selected && selected <= last);
    assert(last - first < LIST_WINDOW_ROWS);
}

int main (void) {
    for (int count = 1; count < 60; count++) {
        for (int selected = 0; selected < count; selected++) {
            // From anywhere, also far away or beyond the ends
            for (int scroll = -200; scroll < 60 * ROW; scroll += 7) {
                check(scroll, count, selected);
            }
            for (int old = 0; old < count; old++) {
                int top = list_window_top(old, count, selected, VISIBLE);
                assert(top >= 0 && (top == 0 || top + VISIBLE <= count));
                assert(selected >= top && selected < top + VISIBLE);
                // As far behind as it can be without a jump, no visible row is missing.
                for (int lag = 0; lag <= list_window_lag(VISIBLE) && top - lag >= 0; lag++) {
                    int first, last;
                    list_window_get((top - lag) * ROW, ROW, HEIGHT, count, selected, &first, &last);
                    assert(first <= top - lag && last >= MIN(count - 1, top - lag + VISIBLE - 1));
                }
            }
        }
    }
    // Back from a folder: the list starts at the top with row 25 to 28 selected.
    for (int selected = 25; selected <= 28; selected++) {
        check(0, 48, selected);
    }
    return 0;
}
