#include "host.h"
#include "menu/disk_pairs.h"

#define PAIRS   "disk_pairs.ini"

static bool is (const char *a, const char *b) {
    return a && b && strcmp(a, b) == 0;
}

int main (void) {
    disk_pairs_init(PAIRS);
    CHECK(disk_pairs_get_game("sd:/a.ndd") == NULL);
    disk_pairs_set("sd:/a.ndd", "sd:/a.z64");
    disk_pairs_set("sd:/b.ndd", "sd:/b.z64");

    // The game can start with either disk, the last one wins. Names can have any character of a path.
    disk_pairs_set("sd:/Kit = [T-En]; #1.ndd", "sd:/a.z64");
    disk_pairs_init(PAIRS);
    CHECK(is(disk_pairs_get_game("sd:/a.ndd"), "sd:/a.z64"));
    CHECK(is(disk_pairs_get_game("sd:/Kit = [T-En]; #1.ndd"), "sd:/a.z64"));
    CHECK(is(disk_pairs_get_disk("sd:/a.z64"), "sd:/Kit = [T-En]; #1.ndd"));

    // Another game for a known disk
    disk_pairs_set("sd:/a.ndd", "sd:/c.z64");
    CHECK(is(disk_pairs_get_game("sd:/a.ndd"), "sd:/c.z64"));
    CHECK(is(disk_pairs_get_disk("sd:/c.z64"), "sd:/a.ndd"));

    // The same pair again writes nothing.
    write_file(PAIRS, "untouched");
    disk_pairs_set("sd:/a.ndd", "sd:/c.z64");
    CHECK(file_is(PAIRS, "untouched"));

    // The oldest pair makes room.
    for (int i = 0; i < 40; i++) {
        char disk[32], game[32];
        snprintf(disk, sizeof(disk), "sd:/%d.ndd", i);
        snprintf(game, sizeof(game), "sd:/%d.z64", i);
        disk_pairs_set(disk, game);
    }
    CHECK(is(disk_pairs_get_game("sd:/39.ndd"), "sd:/39.z64"));
    CHECK(is(disk_pairs_get_game("sd:/24.ndd"), "sd:/24.z64"));
    CHECK(disk_pairs_get_game("sd:/23.ndd") == NULL);

    // A full card or a file that can't be read loses nothing.
    fill_card(PAIRS);
    disk_pairs_set("sd:/x.ndd", "sd:/x.z64");
    disk_pairs_init(PAIRS);
    CHECK(is(disk_pairs_get_game("sd:/39.ndd"), "sd:/39.z64"));
    break_file(PAIRS);
    disk_pairs_init(PAIRS);
    CHECK(disk_pairs_get_game("sd:/39.ndd") == NULL);
    disk_pairs_set("sd:/y.ndd", "sd:/y.z64");
    CHECK(file_is_broken(PAIRS));
    CHECK(is(disk_pairs_get_game("sd:/y.ndd"), "sd:/y.z64"));

    disk_pairs_init("");
    return 0;
}
