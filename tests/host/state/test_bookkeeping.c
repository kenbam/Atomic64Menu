#include "host.h"
#include "menu/bookkeeping.h"

bool rom_info_get_stable_id_for_path (const char *path, char *out, size_t out_len) {
    return false;
}

static void free_list (bookkeeping_item_t *list, int count) {
    for (int i = 0; i < count; i++) {
        path_free(list[i].primary_path);
        path_free(list[i].secondary_path);
    }
}

int main (void) {
    bookkeeping_t books = {0};
    bookkeeping_init("history.ini");
    bookkeeping_load(&books);

    path_t *rom = path_create("sd:/a.z64");
    bookkeeping_history_add(&books, rom, NULL, BOOKKEEPING_TYPE_ROM);
    bookkeeping_favorite_add(&books, rom, NULL, BOOKKEEPING_TYPE_ROM);
    path_free(rom);

    // Power lost during the swap keeps the list.
    CHECK(rename("history.ini", "history.ini.tmp") == 0);
    bookkeeping_load(&books);
    CHECK(strcmp(path_get(books.history_items[0].primary_path), "sd:/a.z64") == 0);
    CHECK(books.favorite_items[0].bookkeeping_type == BOOKKEEPING_TYPE_ROM);

    write_file("history.ini", "[history]\n0_primary_path=x\n0_type=77\n");
    bookkeeping_load(&books);
    CHECK(books.history_items[0].bookkeeping_type == BOOKKEEPING_TYPE_EMPTY);

    free_list(books.history_items, HISTORY_COUNT);
    free_list(books.favorite_items, FAVORITES_COUNT);
    return 0;
}
