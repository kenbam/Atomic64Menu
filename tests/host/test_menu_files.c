#include <assert.h>
#include <stdint.h>
#include <string.h>

static uint32_t rom[0x2000];

static uint32_t io_read (uint32_t address) {
    assert(address >= 0x10000000 && address < 0x10000000 + sizeof(rom) && address % 4 == 0);
    return rom[(address - 0x10000000) / 4];
}

#include "menu_files.c"

/** The header of homebrew has no checksum, so two of them may only differ in the title or the table. */
static void make_rom (uint32_t name, uint32_t files) {
    memset(rom, 0, sizeof(rom));
    rom[0] = 0x80371240;
    rom[0x20 / 4] = name;
    rom[0x1930 / 4] = 0x544F4330;
    rom[0x1934 / 4] = files;
}

int main (void) {
    make_rom(1, 100);
    menu_files_init();
    assert(menu_files_are_there());

    make_rom(2, 200);
    assert(!menu_files_are_there());
    make_rom(2, 100);       // Stopped before the table was replaced
    assert(!menu_files_are_there());
    make_rom(1, 200);       // Another version of the menu
    assert(!menu_files_are_there());
    make_rom(1, 100);
    assert(menu_files_are_there());

    memset(rom, 0, sizeof(rom));    // No table at all
    menu_files_init();
    assert(menu_files_are_there());
    make_rom(2, 200);
    assert(!menu_files_are_there());
    return 0;
}
