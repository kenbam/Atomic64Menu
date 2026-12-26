#include "host.h"
#include "menu/browser_history.h"

static bool expanded = true;
static const entry_t *forgotten;

bool is_memory_expanded (void) {
    return expanded;
}

void folder_list_forget (void) {
}

void browser_grid_forget (const entry_t *list) {
    forgotten = list;
}

/** Every entry has a name of 99 characters. */
static browser_screen_t make_screen (int entries, int selected) {
    browser_screen_t screen = { calloc(entries, sizeof(entry_t)), entries, selected, BROWSER_SORT_ZA };
    for (int i = 0; i < entries; i++) {
        screen.list[i].name = calloc(1, 100);
        memset(screen.list[i].name, 'x', 99);
        screen.list[i].path = (i % 2) ? strdup("sd:/x") : NULL;
    }
    return screen;
}

static void put (const char *path, int entries, int selected) {
    browser_history_put(path, make_screen(entries, selected));
}

/** Returns the selected entry, or -1 if the folder was not kept. */
static int take (const char *path) {
    browser_screen_t screen;
    if (!browser_history_take(path, &screen)) {
        return -1;
    }
    int selected = screen.selected;
    CHECK(screen.sort_mode == BROWSER_SORT_ZA && screen.list[selected].name[98] == 'x');
    browser_screen_free(&screen);
    CHECK(!screen.list && !screen.entries);
    return selected;
}

int main (void) {
    CHECK(take("sd:/") == -1);

    put("sd:/", 10, 7);
    put("sd:/N64", 300, 299);
    CHECK(take("sd:/N6") == -1);
    CHECK(take("sd:/N64") == 299 && take("sd:/N64") == -1);
    CHECK(take("sd:/") == 7);

    // The same folder again replaces the old list.
    browser_screen_t first = make_screen(3, 1);
    browser_history_put("sd:/a", first);
    put("sd:/a", 3, 2);
    CHECK(forgotten == first.list);
    CHECK(take("sd:/a") == 2 && take("sd:/a") == -1);

    // The way back stays, however many other folders were opened.
    char path[32];
    put("sd:/", 10, 1);
    put("sd:/lists", 10, 2);
    for (int i = 0; i < 50; i++) {
        snprintf(path, sizeof(path), "sd:/lists/%d", i);
        put(path, 10, 3);
    }
    CHECK(take("sd:/lists/49") == 3 && take("sd:/lists/44") == 3 && take("sd:/lists/43") == -1);
    CHECK(take("sd:/lists") == 2 && take("sd:/") == 1);
    browser_history_clear();
    CHECK(take("sd:/lists/48") == -1);

    // A small budget keeps less, and never a list that is too large on its own.
    put("sd:/a", 800, 0);
    put("sd:/b", 800, 0);
    CHECK(take("sd:/a") == -1 && take("sd:/b") == 0);
    put("sd:/a", 10, 4);
    put("sd:/b", 10000, 0);
    CHECK(take("sd:/a") == 4 && take("sd:/b") == -1);
    expanded = false;
    put("sd:/b", 800, 0);
    CHECK(take("sd:/b") == -1);
    put("sd:/b", 100, 5);
    CHECK(take("sd:/b") == 5);

    put("sd:/b", 100, 5);
    browser_history_clear();
    CHECK(take("sd:/b") == -1);
    return 0;
}
