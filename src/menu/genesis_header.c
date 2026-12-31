/**
 * @file genesis_header.c
 * @brief Whether a file is a Genesis game that the emulator can play
 * @ingroup menu
 */

#include <stdio.h>
#include <string.h>

#include "genesis_header.h"
#include "utils/fs.h"

/** An .smd file begins with a header of 512 bytes, and its blocks have the odd bytes first. "SEGA" is then "EA" at 0x280. */
static bool is_smd (const uint8_t *start, size_t length) {
    return length >= 0x282 && start[8] == 0xAA && start[9] == 0xBB && memcmp(start + 0x280, "EA", 2) == 0;
}

static bool has_sega (const uint8_t *start, size_t length) {
    for (size_t i = 0x100; i + 4 <= length && i < 0x10D; i++) {
        if (memcmp(start + i, "SEGA", 4) == 0) {
            return true;
        }
    }
    return false;
}

static uint32_t get_long (const uint8_t *at) {
    return ((uint32_t)at[0] << 24) | (at[1] << 16) | (at[2] << 8) | at[3];
}

bool genesis_header_has_extension (const char *path) {
    static const char *extensions[] = { "md", "gen", "smd", "bin", NULL };
    return file_has_extensions((char *)path, extensions);
}

genesis_check_t genesis_header_check (const char *path, const uint8_t *start, size_t length, long long size) {
    static const char *shared[] = { "md", "bin", NULL };
    bool smd = is_smd(start, length);
    bool is_game = smd || has_sega(start, length);
    if (!is_game && length >= 8 && !file_has_extensions((char *)path, shared)) {
        // The stack and the first instruction
        uint32_t stack = get_long(start), first = get_long(start + 4);
        is_game = !(first & 1) && first >= 8 && first < GENESIS_MAX_SIZE && (!stack || (stack >> 16) == 0xFF || stack == 0x1000000);
    }
    if (!is_game) {
        return GENESIS_NOT_A_GAME;
    }
    return size > (smd ? GENESIS_MAX_SMD_SIZE : GENESIS_MAX_SIZE) ? GENESIS_TOO_LARGE : GENESIS_GAME;
}

/** The code of Acclaim's large cartridges begins with LEA $200000,A0 and LEA $200001,A1. NBA Jam Tournament Edition has nothing in its header. */
static bool has_acclaim_code (const uint8_t *start, size_t length) {
    static const uint8_t code[] = { 0x41, 0xF9, 0x00, 0x20, 0x00, 0x00, 0x43, 0xF9, 0x00, 0x20, 0x00, 0x01 };
    for (size_t i = 0x200; i + sizeof(code) <= length; i += 2) {
        if (memcmp(start + i, code, sizeof(code)) == 0) {
            return true;
        }
    }
    return false;
}

/** Games of up to 2 MB with a battery that their header doesn't name. The emulator gives them memory at 0x200000. */
static bool has_unnamed_battery (const uint8_t *start) {
    static const char *serials[] = {
        "MK-1225",      // NFL Football '94 Starring Joe Montana
        "T-50086",      // PGA Tour Golf
        "T-50166",      // Might and Magic II
        "T-50216",      // Starflight
        "T-50286",      // Buck Rogers
        "T-172036",     // NHL 96
        "T-172046",     // College Football USA 96
        "T-172176",     // NHL 98
        "T-172186",     // NBA Live 98
        "T-172196",     // Madden NFL 98
    };
    const char *serial = (const char *)start + 0x183;
    for (size_t i = 0; i < sizeof(serials) / sizeof(*serials); i++) {
        size_t length = strlen(serials[i]);
        if (memcmp(serial, serials[i], length) == 0 && (serial[length] == ' ' || serial[length] == '-')) {
            return true;
        }
    }
    return false;
}

bool genesis_header_needs_upper (const uint8_t *start, size_t length, long long size) {
    return size >= GENESIS_UPPER_AT + GENESIS_UPPER_BYTES && !is_smd(start, length) && length >= 0x1BC && memcmp(start + 0x1B0, "RA", 2) != 0;
}

bool genesis_header_has_save (const uint8_t *start, size_t length, long long size, const uint8_t *upper) {
    if (is_smd(start, length)) {
        // Only the odd bytes are here: of "RA", of the kind, and of the address 0x20....
        const uint8_t *odd = start + 0x200 + 0x1B0 / 2;
        return length >= 0x2DB && size <= 0x200200 && odd[0] == 'A' && odd[1] == ' ' && odd[2] == 0x20;
    }
    if (length < 0x1BC) {
        return false;
    }
    bool is_large = size > 0x200000;
    if (is_large && has_acclaim_code(start, length)) {
        return true;
    }
    const uint8_t *header = upper && genesis_header_needs_upper(start, length, size) ? upper : start;
    if (memcmp(header + 0x1B0, "RA", 2) != 0) {
        return !is_large && has_unnamed_battery(start);
    }
    uint8_t kind = header[0x1B2];
    uint32_t from = get_long(header + 0x1B4), to = get_long(header + 0x1B8);
    if (kind == 0xE8 && (is_large ? from >> 1 == 0x100000 : to == from)) {
        // Serial memory. In smaller games its address is always the same, whatever the header says
        return true;
    }
    bool is_serial = (kind & 0x18) == 0x08;
    return (kind & 0x40) && !is_serial && from >= 0x200000 && (from >= size || from >> 16 == 0x20) && from < 0x400000 && to > from;
}

genesis_check_t genesis_header_check_file (const char *path) {
    uint8_t start[GENESIS_START_BYTES];
    FILE *f = fopen(path, "rb");
    if (!f) {
        return GENESIS_NOT_A_GAME;
    }
    setbuf(f, NULL);
    size_t length = fread(start, 1, sizeof(start), f);
    long long size = !ferror(f) && fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    fclose(f);
    return size < 0 ? GENESIS_NOT_A_GAME : genesis_header_check(path, start, length, size);
}
