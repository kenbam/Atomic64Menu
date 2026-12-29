// Which SNES games have a chip that the emulator lacks. With files as arguments, it prints the chip of each one.
#include <stdint.h>

#include "host.h"
#include "menu/snes_header.h"

static bool has_expansion_pak;

static const char *get_chip (int copier, int map, int chips, int checksum, int size) {
    static uint8_t rom[0x10200];
    memset(rom, 0, sizeof(rom));
    uint8_t *header = &rom[copier + 0x7FC0];
    header[-1] = 0x10;
    header[0x1A] = 0x33;
    header[0x15] = map;
    header[0x16] = chips;
    header[0x1C] = ~0x34;
    header[0x1D] = ~0x12;
    header[0x1E] = checksum & 0xFF;
    header[0x1F] = checksum >> 8;
    FILE *f = fmemopen(rom, size, "rb");
    const char *chip = snes_header_get_missing_chip(f, size, has_expansion_pak);
    fclose(f);
    return chip ? chip : "";
}

int main (int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        CHECK(f && fseek(f, 0, SEEK_END) == 0);
        const char *chip = snes_header_get_missing_chip(f, ftell(f), true);
        printf("%s: %s\n", chip ? chip : "none", argv[i]);
        fclose(f);
    }

    CHECK(!strcmp(get_chip(0, 0x20, 0x13, 0x1234, 0x10000), "Super FX"));
    CHECK(!strcmp(get_chip(0x200, 0x20, 0x1A, 0x1234, 0x10200), "Super FX"));
    CHECK(!strcmp(get_chip(0, 0x23, 0x35, 0x1234, 0x10000), "SA-1"));
    CHECK(!strcmp(get_chip(0, 0x32, 0x45, 0x1234, 0x10000), "S-DD1"));
    CHECK(!strcmp(get_chip(0, 0x20, 0xF3, 0x1234, 0x10000), "Cx4"));
    has_expansion_pak = true;
    CHECK(!strcmp(get_chip(0, 0x20, 0xF3, 0x1234, 0x10000), ""));
    CHECK(!strcmp(get_chip(0, 0x20, 0x13, 0x1234, 0x10000), "Super FX"));
    // A plain game, one with a DSP chip, a wrong checksum, and a file that is too short
    CHECK(!strcmp(get_chip(0, 0x30, 0x02, 0x1234, 0x10000), ""));
    CHECK(!strcmp(get_chip(0, 0x31, 0x05, 0x1234, 0x10000), ""));
    CHECK(!strcmp(get_chip(0, 0x23, 0x35, 0x1235, 0x10000), ""));
    CHECK(!strcmp(get_chip(0, 0x23, 0x35, 0x1234, 0x7FD0), ""));
    return 0;
}
