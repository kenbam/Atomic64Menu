#include <unistd.h>

#include "host.h"
#include "menu/bookkeeping.h"

static uint64_t now_us;
uint64_t get_ticks_us (void) { return now_us; }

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
    path_t *disk = path_create("sd:/b.ndd");
    bookkeeping_history_add(&books, disk, rom, BOOKKEEPING_TYPE_DISK);

    // Playing the same again changes nothing, so nothing is written.
    CHECK(remove("history.ini") == 0);
    bookkeeping_history_add(&books, disk, rom, BOOKKEEPING_TYPE_DISK);
    bookkeeping_favorite_add(&books, rom, NULL, BOOKKEEPING_TYPE_ROM);
    CHECK(access("history.ini", F_OK) != 0);
    bookkeeping_save(&books);
    path_free(disk);
    path_free(rom);

    // A save that fails once is tried again.
    char *list = read_file("history.ini");
    remove("history.ini");
    fill_card("history.ini");
    bookkeeping_save(&books);
    bookkeeping_poll(&books);
    CHECK(access("history.ini", F_OK) != 0);
    now_us += 4000000;
    bookkeeping_poll(&books);
    CHECK(file_is("history.ini", list) && !bookkeeping_take_failure());
    // Or at once when a game starts. Without a failure this writes nothing.
    remove("history.ini");
    bookkeeping_save_again(&books);
    CHECK(access("history.ini", F_OK) != 0);
    fill_card("history.ini");
    bookkeeping_save(&books);
    bookkeeping_save_again(&books);
    CHECK(file_is("history.ini", list));
    free(list);

    // Power lost during the swap keeps the list.
    CHECK(rename("history.ini", "history.ini.tmp") == 0);
    bookkeeping_load(&books);
    CHECK(strcmp(path_get(books.history_items[0].primary_path), "sd:/b.ndd") == 0);
    CHECK(strcmp(path_get(books.history_items[0].secondary_path), "sd:/a.z64") == 0);
    CHECK(books.history_items[0].bookkeeping_type == BOOKKEEPING_TYPE_DISK);
    CHECK(strcmp(path_get(books.history_items[1].primary_path), "sd:/a.z64") == 0);
    CHECK(books.history_items[2].bookkeeping_type == BOOKKEEPING_TYPE_EMPTY && books.favorite_items[1].bookkeeping_type == BOOKKEEPING_TYPE_EMPTY);
    CHECK(books.favorite_items[0].bookkeeping_type == BOOKKEEPING_TYPE_ROM);

    write_file("history.ini", "[history]\n0_primary_path=x\n0_type=77\n");
    bookkeeping_load(&books);
    CHECK(books.history_items[0].bookkeeping_type == BOOKKEEPING_TYPE_EMPTY);

    // A game for an emulator keeps its type. Favorites of an earlier version have the type of an N64 game.
    path_t *nes = path_create("sd:/NES/c.nes");
    bookkeeping_history_add(&books, nes, NULL, BOOKKEEPING_TYPE_EMULATED);
    path_free(nes);
    bookkeeping_load(&books);
    CHECK(books.history_items[0].bookkeeping_type == BOOKKEEPING_TYPE_EMULATED);
    CHECK(strcmp(path_get(books.history_items[0].primary_path), "sd:/NES/c.nes") == 0);
    write_file("history.ini", "[favorite]\n0_primary_path=sd:/a.GB\n0_game_id=ABCD-00-0000000000000000\n0_type=1\n");
    bookkeeping_load(&books);
    CHECK(books.favorite_items[0].bookkeeping_type == BOOKKEEPING_TYPE_EMULATED && books.favorite_items[0].game_id[0] == '\0');

    // The others move up, and it stays removed.
    write_file("history.ini", "[history]\n0_primary_path=sd:/a.z64\n0_type=1\n1_primary_path=sd:/b.z64\n1_type=1\n2_primary_path=sd:/c.z64\n2_type=1\n");
    bookkeeping_load(&books);
    bookkeeping_history_remove(&books, 1);
    bookkeeping_history_remove(&books, 5);
    bookkeeping_load(&books);
    CHECK(strcmp(path_get(books.history_items[0].primary_path), "sd:/a.z64") == 0);
    CHECK(strcmp(path_get(books.history_items[1].primary_path), "sd:/c.z64") == 0);
    CHECK(books.history_items[2].bookkeeping_type == BOOKKEEPING_TYPE_EMPTY);

    free_list(books.history_items, HISTORY_COUNT);
    free_list(books.favorite_items, FAVORITES_COUNT);
    return 0;
}
