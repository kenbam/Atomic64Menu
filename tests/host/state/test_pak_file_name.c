#include "host.h"
#include "menu/pak_file_name.h"

static struct tm when;

static bool becomes (const char *file_name, const char *expected) {
    char title[64];
    pak_file_name_split(file_name, title, sizeof(title), &when);
    if (strcmp(title, expected) != 0) {
        fprintf(stderr, "%s: %s\n", file_name, title);
    }
    return strcmp(title, expected) == 0;
}

int main (void) {
    CHECK(becomes("Save 2026-12-26 01.23 MARIO KART 64.paknote", "Mario Kart 64"));
    CHECK(when.tm_year == 126 && when.tm_mon == 11 && when.tm_mday == 26 && when.tm_hour == 1 && when.tm_min == 23);
    CHECK(becomes("Pak 2026-12-25 22.01 NBA JAM 2000 +12.pak", "NBA Jam 2000 and 12 more"));
    CHECK(becomes("Pak 2026-12-25 22.01 NBA JAM 2000 +12 (2).pak", "NBA Jam 2000 and 12 more (2)"));
    CHECK(becomes("Pak 2026-12-25 22.01 TUROK II-ZELDA'S T3.pak", "Turok II-Zelda's T3"));
    CHECK(becomes("Pak 2026-12-25 22.01 F-1 before erasing.pak", "F-1 before erasing"));
    CHECK(becomes("Pak 2026-12-25 22.01 MARIO KART 64 before erase.pak", "Mario Kart 64 before erase"));
    CHECK(when.tm_mday == 25);

    // Without a name, a date, or an extension
    CHECK(becomes("Pak 2026-12-25 22.01.pak", "Controller Pak"));
    CHECK(becomes("My SAVES.mpk", "My SAVES") && when.tm_mday == 0);
    CHECK(becomes("Pak 2026-99-25 22.01 X.pak", "Pak 2026-99-25 22.01 X") && when.tm_mday == 0);
    CHECK(becomes("Pak", "Pak") && becomes("", ""));
    return 0;
}
