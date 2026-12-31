// Which files the Genesis emulator may play, the 2 MB it always reads, and which games save.
#include <stdint.h>

#include "host.h"
#include "menu/genesis_header.h"
#include "menu/game_type.h"

// The cartridge as the emulator sees it, and the DMA to it
#define CART_SIZE   (0x500000)
static uint8_t cart[CART_SIZE];
static void pi_dma_read_data (void *src, void *dst, size_t length) { memcpy(dst, &cart[(uintptr_t)src - 0x10000000], length); }
static void pi_dma_write_data (void *src, void *dst, size_t length) {
    CHECK(((uintptr_t)dst & 1) == 0 && (length & 1) == 0 && ((uintptr_t)src & 7) == 0);
    memcpy(&cart[(uintptr_t)dst - 0x10000000], src, length);
}
#define FLASHCART_UTILS_H__
#include "menu/cart_fill.c"

static uint8_t file[GENESIS_START_BYTES];

/** A header as in a plain ROM. */
static void make_game (bool sega, uint32_t stack, uint32_t first) {
    memset(file, 0, sizeof(file));
    file[0] = stack >> 24; file[1] = stack >> 16; file[2] = stack >> 8; file[3] = stack;
    file[4] = first >> 24; file[5] = first >> 16; file[6] = first >> 8; file[7] = first;
    if (sega) {
        memcpy(&file[0x100], "SEGA MEGA DRIVE ", 16);
    }
}

static genesis_check_t check (const char *name, long long size) {
    return genesis_header_check(name, file, sizeof(file), size);
}

static void test_names (void) {
    const char *games[] = { "g.md", "g.GEN", "g.Smd", "g.bin", "dir/g.md" };
    for (size_t i = 0; i < sizeof(games) / sizeof(games[0]); i++) {
        CHECK(genesis_header_has_extension(games[i]) && game_type_get_system(games[i]));
    }
    const char *others[] = { "g.mdx", "g.m", "g", "g.sms", "g.z64", "g.txt", "md" };
    for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++) {
        CHECK(!genesis_header_has_extension(others[i]));
    }
    CHECK(!strcmp(game_type_get_system("g.md")->short_name, game_type_get_system("g.smd")->short_name) && strcmp(game_type_get_system("g.md")->short_name, game_type_get_system("g.sfc")->short_name));
    CHECK(!strcmp(game_type_get_folder_system("Genesis")->short_name, "Genesis") && !strcmp(game_type_get_folder_system("Mega Drive (Europe)")->short_name, "Genesis"));
    CHECK(!strcmp(game_type_get_folder_system("Sega Genesis")->name, "Sega Genesis") && !game_type_get_folder_system("Documents"));
}

static void test_sega (void) {
    // .md and .bin need "SEGA" between 0x100 and 0x10F, wherever the addresses point
    make_game(true, 0xFF0000, 0x200);
    CHECK(check("g.md", 1024) == GENESIS_GAME && check("g.bin", 1024) == GENESIS_GAME);
    make_game(false, 0xFF0000, 0x200);
    CHECK(check("g.md", 1024) == GENESIS_NOT_A_GAME && check("g.BIN", 1024) == GENESIS_NOT_A_GAME);
    CHECK(check("g.gen", 1024) == GENESIS_GAME && check("g.smd", 1024) == GENESIS_GAME);
    // The text can start anywhere from 0x100 to 0x10C
    for (int at = 0xF0; at < 0x120; at++) {
        make_game(false, 0, 0);
        memcpy(&file[at], "SEGA", 4);
        CHECK((check("g.md", 1024) == GENESIS_GAME) == (at >= 0x100 && at <= 0x10C));
    }
    // Markdown
    memset(file, 'x', sizeof(file));
    memcpy(file, "# Title\n\nSome text about SEGA", 29);
    CHECK(check("README.md", 2000) == GENESIS_NOT_A_GAME && check("README.md", 1 << 24) == GENESIS_NOT_A_GAME);
    // Too short to tell
    CHECK(genesis_header_check("g.md", file, 0, 0) == GENESIS_NOT_A_GAME && genesis_header_check("g.gen", file, 0, 0) == GENESIS_NOT_A_GAME);
    CHECK(genesis_header_check("g.gen", file, 7, 7) == GENESIS_NOT_A_GAME);
}

static void test_vectors (void) {
    // Without "SEGA" a .gen or .smd file plays if the emulator would start it
    static const struct { uint32_t stack, first; bool game; } cases[] = {
        { 0xFF0000, 0x200, true }, { 0, 0x200, true }, { 0x1000000, 0x200, true }, { 0xFFFFFE, 8, true }, { 0xFF0000, 0x3FFFFE, true },
        { 0xFF0000, 0x201, false }, { 0xFF0000, 6, false }, { 0xFF0000, 0x400000, false }, { 0x800000, 0x200, false }, { 0xFE0000, 0x200, false },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        make_game(false, cases[i].stack, cases[i].first);
        CHECK((check("g.gen", 4096) == GENESIS_GAME) == cases[i].game && (check("g.smd", 4096) == GENESIS_GAME) == cases[i].game);
        CHECK(check("g.md", 4096) == GENESIS_NOT_A_GAME && check("g.bin", 4096) == GENESIS_NOT_A_GAME);
    }
}

static void make_smd (void) {
    memset(file, 0, sizeof(file));
    file[0] = 16; file[1] = 3; file[8] = 0xAA; file[9] = 0xBB;
    memcpy(&file[0x280], "EA", 2);
}

static void test_smd (void) {
    make_smd();
    for (int i = 0; i < 4; i++) {
        const char *names[] = { "g.smd", "g.md", "g.bin", "g.gen" };
        CHECK(check(names[i], 0x200 + 0x4000 * 4) == GENESIS_GAME);
    }
    // All three signs
    for (int sign = 0; sign < 3; sign++) {
        make_smd();
        sign == 0 ? (void)(file[8] = 0xAB) : sign == 1 ? (void)(file[9] = 0) : (void)(file[0x281] = 'B');
        CHECK(check("g.md", 4096) == GENESIS_NOT_A_GAME);
    }
}

static void test_sizes (void) {
    // Plain: 4 MB at most. An .smd has 512 bytes more.
    make_game(true, 0xFF0000, 0x200);
    const char *plain[] = { "g.md", "g.gen", "g.bin", "g.smd" };
    for (int i = 0; i < 4; i++) {
        CHECK(check(plain[i], 4194303) == GENESIS_GAME && check(plain[i], 4194304) == GENESIS_GAME);
        CHECK(check(plain[i], 4194305) == GENESIS_TOO_LARGE && check(plain[i], 4194816) == GENESIS_TOO_LARGE && check(plain[i], 1LL << 32) == GENESIS_TOO_LARGE);
        CHECK(check(plain[i], 0) == GENESIS_GAME);
    }
    make_smd();
    const char *packed[] = { "g.smd", "g.md" };
    for (int i = 0; i < 2; i++) {
        CHECK(check(packed[i], 4194815) == GENESIS_GAME && check(packed[i], 4194816) == GENESIS_GAME);
        CHECK(check(packed[i], 4194817) == GENESIS_TOO_LARGE);
    }
    // A large file that is no game is not a game, so that a large text can open as text.
    memset(file, 'a', sizeof(file));
    CHECK(check("g.md", 5000000) == GENESIS_NOT_A_GAME);
}

static void put_battery (uint8_t kind, uint32_t from, uint32_t to) {
    memcpy(&file[0x1B0], "RA", 2);
    file[0x1B2] = kind;
    file[0x1B3] = ' ';
    for (int i = 0; i < 4; i++) {
        file[0x1B4 + i] = from >> (24 - 8 * i);
        file[0x1B8 + i] = to >> (24 - 8 * i);
    }
}

static void test_battery (void) {
    make_game(true, 0xFF0000, 0x200);
    CHECK(!genesis_header_has_save(file, sizeof(file), 1048576, NULL));
    put_battery(0xF8, 0x200001, 0x203FFF);
    CHECK(genesis_header_has_save(file, sizeof(file), 1048576, NULL) && genesis_header_has_save(file, sizeof(file), 2097152, NULL));
    CHECK(genesis_header_has_save(file, sizeof(file), 3145728, NULL) && !genesis_header_has_save(file, 0x1BB, 1048576, NULL));     // Phantasy Star IV
    put_battery(0xF8, 0x210001, 0x213FFF);
    CHECK(!genesis_header_has_save(file, sizeof(file), 3145728, NULL) && genesis_header_has_save(file, sizeof(file), 1048576, NULL));
    put_battery(0xE8, 0x200001, 0x200001);      // Serial memory
    CHECK(genesis_header_has_save(file, sizeof(file), 2097152, NULL) && genesis_header_has_save(file, sizeof(file), 3145728, NULL));
    put_battery(0xE8, 0x30D41, 0x30D41);        // Sports Talk Baseball
    CHECK(genesis_header_has_save(file, sizeof(file), 1048576, NULL));
    put_battery(0xE8, 0x200001, 0x203FFF);
    CHECK(!genesis_header_has_save(file, sizeof(file), 1048576, NULL));
    put_battery(0xE0, 0x200000, 0x20FFFF);
    CHECK(genesis_header_has_save(file, sizeof(file), 1048576, NULL));
    put_battery(0xA0, 0x200000, 0x20FFFF);      // No battery
    CHECK(!genesis_header_has_save(file, sizeof(file), 1048576, NULL));
    put_battery(0xF8, 0xFF0000, 0xFFFFFF);
    CHECK(!genesis_header_has_save(file, sizeof(file), 1048576, NULL));
    file[0x1B0] = 'r';
    CHECK(!genesis_header_has_save(file, sizeof(file), 1048576, NULL));
    make_smd();
    CHECK(!genesis_header_has_save(file, sizeof(file), 1049088, NULL));
    memcpy(&file[0x2D8], "A \x20", 3);
    CHECK(genesis_header_has_save(file, sizeof(file), 1049088, NULL));
}

/** Games that only their serial number tells. */
static void test_unnamed_battery (void) {
    make_game(true, 0xFF0000, 0x200);
    const char *saving[] = { "GM T-50286 -00", "GM T-50166 -01", "GM T-172036-00", "GM MK-1225 -00" };
    for (int i = 0; i < 4; i++) {
        memcpy(&file[0x180], saving[i], 14);
        CHECK(genesis_header_has_save(file, sizeof(file), 2097152, NULL) && !genesis_header_has_save(file, sizeof(file), 2097153, NULL));
        CHECK(!genesis_header_has_save(file, 0x1BB, 1048576, NULL));
    }
    const char *others[] = { "GM T-50287 -00", "GM T-1720361-0", "GM MK-12251-00", "              " };
    for (int i = 0; i < 4; i++) {
        memcpy(&file[0x180], others[i], 14);
        CHECK(!genesis_header_has_save(file, sizeof(file), 1048576, NULL));
    }
}

static void test_battery_large (void) {
    static uint8_t start[4096], upper[GENESIS_UPPER_BYTES];
    static const uint8_t code[] = { 0x41, 0xF9, 0x00, 0x20, 0x00, 0x00, 0x43, 0xF9, 0x00, 0x20, 0x00, 0x01 };
    const long long size = 3145728;
    // Acclaim's code, with nothing in the header
    memcpy(&start[0xAC4], code, sizeof(code));
    CHECK(genesis_header_has_save(start, sizeof(start), size, NULL) && !genesis_header_has_save(start, sizeof(start), 2097152, NULL));
    CHECK(!genesis_header_has_save(start, 0xAC4 + sizeof(code) - 1, size, NULL));
    memset(start, 0, sizeof(start));
    memcpy(&start[sizeof(start) - sizeof(code)], code, sizeof(code));
    CHECK(genesis_header_has_save(start, sizeof(start), size, NULL));
    // The second header, only if the first has none
    memset(start, 0, sizeof(start));
    make_game(true, 0xFF0000, 0x200);
    put_battery(0xF8, 0x200001, 0x2003FF);
    memcpy(upper, file, sizeof(upper));
    CHECK(genesis_header_needs_upper(start, sizeof(start), 4194304) && !genesis_header_needs_upper(start, sizeof(start), 2097152) && !genesis_header_needs_upper(file, sizeof(file), 4194304));
    CHECK(genesis_header_has_save(start, sizeof(start), 4194304, upper) && !genesis_header_has_save(start, sizeof(start), 4194304, NULL));
    CHECK(!genesis_header_has_save(start, sizeof(start), 2097152, upper));
}

/** What the emulator does not play is only read, and at least 2 MB from 0x200000 are read. */
static void test_fill (void) {
    const uint32_t base = 0x200000;
    for (int round = 0; round < 12; round++) {
        static const uint32_t sizes[] = { 0, 1, 2, 0x3FFF, 0x4000, 0x4001, 0x1FF9, 0x80000, 0x100001, 0x1FFFFE, 0x200000, 0x200200 };
        uint32_t size = sizes[round];
        memset(cart, 0x5A, sizeof(cart));                           // The program before
        for (uint32_t i = 0; i < size; i++) {
            cart[base + i] = i * 7 + 1;                             // The game
        }
        CHECK(cart_fill(base + size, base + GENESIS_READ_SIZE, 0xFF));
        for (uint32_t i = 0; i < size; i++) {
            CHECK(cart[base + i] == (uint8_t)(i * 7 + 1));
        }
        for (uint32_t i = size; i < GENESIS_READ_SIZE; i++) {
            CHECK(cart[base + i] == 0xFF);
        }
        CHECK(cart[base - 1] == 0x5A && cart[0] == 0x5A);
        // Nothing behind the end, though the memory is written in pages
        CHECK(cart[base + GENESIS_READ_SIZE] == 0x5A && cart[base + 0x204000] == 0x5A);
    }
    CHECK(cart_fill(5, 5, 0xFF) && cart_fill(9, 5, 0xFF));
    // The note below the game replaces an old one and keeps the rest of its page
    memset(cart, 0x5A, sizeof(cart));
    memcpy(&cart[GENESIS_SIZE_NOTE], "GSIZ\1\2\3\4", 8);
    const uint8_t note[8] = { 'G', 'S', 'I', 'Z', 0, 0x10, 0x02, 0 };
    CHECK(cart_write(GENESIS_SIZE_NOTE, note, 8) && !memcmp(&cart[GENESIS_SIZE_NOTE], note, 8));
    CHECK(cart[GENESIS_SIZE_NOTE - 1] == 0x5A && cart[0x200000] == 0x5A && cart[0x1FC000] == 0x5A && !cart_write(0x3FFC, note, 8));
}

int main (void) {
    test_names();
    test_sega();
    test_vectors();
    test_smd();
    test_sizes();
    test_battery();
    test_unnamed_battery();
    test_battery_large();
    test_fill();
    return 0;
}
