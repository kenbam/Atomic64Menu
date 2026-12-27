#include "host.h"
#include "menu/cheat_list.h"

int cheats_get_size (const uint32_t *codes, const char game_code[4]) {
    return codes[0] == 0x80000008 ? -1 : 12;
}

size_t cheats_get_space (const char game_code[4]) {
    return 1000;
}

int main (void) {
    write_file("a.txt",
        ": 80000001 0001 Zebra Mario\n\n"
        ": 80000002 0001\n\n"
        ": 80000003 0001 \"Alien\" trees\n\n"
        ": 80000004 0001 Level Select\n\n"
        ": 80000005 0001 Unlock everything\n\n"
        ": 80000006 0001 Infinite Money\n\n"
        ": 80000007 0001 Stop Timer\n\n"
        ": 80000008 0001 Infinite Ammo\n\n"
        ": 80000009 0001 No Health Bar\n\n"
        ": 8000000A 0001 Infinite Health P1\n\n"
        ": 8000000B 0001 infinite lives\n\n"
        ": 8000000C 0001 Infinite Lives\n\n"
        ": 8000000B 0001 infinite lives\n\n"
        ": 8000000D 0001 + 8006992F FFFF +\n\n"
        ": 8000000E 0001 Olive Yoshi, sometimes\n\n"
        ": 8000000F 0001 Always 1 Life\n\n"
        ": 80000010 0001 Rabbits\n\n"
        ": 80000011 0001 10th star\n\n"
        ": 80000012 0001 2nd star\n\n"
        ": 80000013 0001 P1 Always The Bomb ***\n");
    static const char *expected[] = {
        "Rabbits", "infinite lives", "Infinite Lives", "Infinite Health P1", "Stop Timer", "Infinite Money", "Unlock everything",
        "Level Select", "2nd star", "10th star", "\"Alien\" trees", "Always 1 Life", "No Health Bar", "Olive Yoshi, sometimes", "P1 Always The Bomb", "Zebra Mario",
    };
    cheat_list_t *list = cheat_list_load("a.txt", "NSME", &(bool){ false });
    CHECK(list && list->count == 20);
    list->cheats[16].on = true;
    cheat_list_sort(list);
    CHECK(list->count == 19 && list->cheats[0].on && !list->cheats[1].on);
    int count = sizeof(expected) / sizeof(expected[0]);
    for (int i = 0; i < count; i++) {
        CHECK(strcasecmp(list->cheats[i].name, expected[i]) == 0);
    }
    CHECK(list->cheats[1].same_name == 2 && list->cheats[1].same_name_number == 1 && list->cheats[2].same_name_number == 2);
    CHECK(list->cheats[0].same_name == 1);
    // Names that are only codes
    CHECK(strstr(list->cheats[16].name, "80") && strstr(list->cheats[17].name, "80"));
    // What can't run in this game
    CHECK(strcmp(list->cheats[18].name, "Infinite Ammo") == 0);
    cheat_list_free(list);
    return 0;
}
