#include <unistd.h>

#include "host.h"
#include "menu/datel_codes.h"

int main (void) {
    cheat_file_code_t *codes = get_cheat_codes();
    uint32_t list[MAX_CHEAT_CODE_ARRAYLIST_SIZE];

    write_file("a.txt",
        "# comment\r\n8033B21D 0064 Infinite lives\r\n: 80207723 0001\r\nnot a code\r\n\r\n8010DD90 0002 A description much longer than fits in the field\r\n");
    load_cheats_from_file("a.txt");
    CHECK(codes[0].address == 0x8033B21D && codes[0].value == 0x64 && codes[0].enabled);
    CHECK(strcmp(codes[0].description, "Infinite lives") == 0);
    CHECK(codes[1].address == 0x80207723 && !codes[1].enabled);
    CHECK(strlen(codes[2].description) == 31 && codes[3].address == 0);
    CHECK(generate_enabled_cheats_array(codes, list) == 6);

    // Unsaved edits stay for the same game but don't reach another one.
    codes[1].enabled = true;
    use_cheats_from_file("a.txt");
    CHECK(codes[1].enabled);
    use_cheats_from_file("missing.txt");
    CHECK(generate_enabled_cheats_array(codes, list) == 2);

    // Codes that don't fit survive a save.
    char text[4096] = "", expected[4096] = "";
    for (int i = 0; i < 70; i++) {
        char line[32];
        snprintf(line, sizeof(line), "80%06X 0001\n", i + 1);
        strcat(text, line);
        if (i == 0) {
            strcat(expected, ": ");
        }
        strcat(expected, line);
    }
    write_file("b.txt", text);
    load_cheats_from_file("b.txt");
    CHECK(generate_enabled_cheats_array(codes, list) == MAX_CHEAT_CODE_ARRAYLIST_SIZE);
    codes[0].enabled = false;
    CHECK(save_cheats_to_file("b.txt") && file_is("b.txt", expected));

    fill_card("b.txt");
    CHECK(!save_cheats_to_file("b.txt") && file_is("b.txt", expected));
    remove("b.txt.tmp");

    write_file("empty.txt", "");
    load_cheats_from_file("empty.txt");
    CHECK(codes[0].address == 0);
    return 0;
}
