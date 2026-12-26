#include "host.h"
#include "menu/manual_pages.h"

#define PAGES   "manual_pages.ini"

int main (void) {
    manual_pages_init(PAGES);
    CHECK(manual_pages_get("sd:/a/manual", 3) == 3);
    manual_pages_set("sd:/a/manual", 12);
    manual_pages_set("sd:/b/manual", 5);
    manual_pages_set("sd:/a/manual", 14);
    manual_pages_init(PAGES);
    CHECK(manual_pages_get("sd:/a/manual", 3) == 14 && manual_pages_get("sd:/b/manual", 3) == 5);

    // The same page again writes nothing.
    write_file(PAGES, "untouched");
    manual_pages_set("sd:/b/manual", 5);
    CHECK(file_is(PAGES, "untouched"));

    // The manual that was not read for the longest time makes room.
    for (int i = 0; i < 40; i++) {
        char manual[32];
        snprintf(manual, sizeof(manual), "sd:/%d/manual", i);
        manual_pages_set(manual, i);
    }
    CHECK(manual_pages_get("sd:/39/manual", 1) == 39 && manual_pages_get("sd:/8/manual", 1) == 8);
    CHECK(manual_pages_get("sd:/7/manual", 1) == 1);

    // A full card or a file that can't be read loses nothing.
    fill_card(PAGES);
    manual_pages_set("sd:/39/manual", 2);
    manual_pages_init(PAGES);
    CHECK(manual_pages_get("sd:/39/manual", 1) == 39);
    break_file(PAGES);
    manual_pages_init(PAGES);
    CHECK(manual_pages_get("sd:/39/manual", 1) == 1);
    manual_pages_set("sd:/39/manual", 4);
    CHECK(file_is_broken(PAGES) && manual_pages_get("sd:/39/manual", 1) == 4);

    manual_pages_init("");
    return 0;
}
