/**
 * @file game_type.c
 * @brief What starts a game: the console, the disk drive or an emulator
 * @ingroup menu
 */

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "game_type.h"
#include "utils/fs.h"

static const game_system_t systems[] = {
    { "nes", "NES", "NES", CARTRIDGE_NES },
    { "sfc", "SNES", "Super Nintendo", CARTRIDGE_SNES },
    { "smc", "SNES", "Super Nintendo", CARTRIDGE_SNES },
    { "gb", "GB", "Game Boy", CARTRIDGE_GAME_BOY },
    { "gbc", "GBC", "Game Boy Color", CARTRIDGE_GAME_BOY_COLOR },
    { "sms", "SMS", "Master System", CARTRIDGE_MASTER_SYSTEM },
    { "gg", "GG", "Game Gear", CARTRIDGE_GAME_GEAR },
    { "sg", "SG-1000", "SG-1000", CARTRIDGE_MASTER_SYSTEM },
    { "chf", "Channel F", "Fairchild Channel F", CARTRIDGE_OWN },
    // .md and .bin also name other files. The page of the game looks into them, see genesis_header.h.
    { "md", "Genesis", "Sega Genesis", CARTRIDGE_GENESIS },
    { "gen", "Genesis", "Sega Genesis", CARTRIDGE_GENESIS },
    { "smd", "Genesis", "Sega Genesis", CARTRIDGE_GENESIS },
    { "bin", "Genesis", "Sega Genesis", CARTRIDGE_GENESIS },
};
#define SYSTEMS_COUNT   (sizeof(systems) / sizeof(systems[0]))

bool game_type_is_rom (const char *path) {
    static const char *extensions[] = { "z64", "n64", "v64", "rom", NULL };
    return file_has_extensions((char *)path, extensions);
}

bool game_type_is_disk (const char *path) {
    static const char *extensions[] = { "ndd", NULL };
    return file_has_extensions((char *)path, extensions);
}

bool game_type_is_emulated (const char *path) {
    return game_type_get_system(path) != NULL;
}

const game_system_t *game_type_get_system (const char *path) {
    const char *extension = strrchr(path, '.');
    for (size_t i = 0; extension && i < SYSTEMS_COUNT; i++) {
        if (strcasecmp(extension + 1, systems[i].extension) == 0) {
            return &systems[i];
        }
    }
    return NULL;
}

/** Whether `part` is in the name as whole words. */
static bool has_words (const char *name, const char *part) {
    size_t length = strlen(part);
    int first = tolower((unsigned char)part[0]);
    for (const char *at = name; *at; at++) {
        // Calling strncasecmp for every letter is slow, and in some builds the two push each other out of the cache.
        if (tolower((unsigned char)*at) == first && strncasecmp(at, part, length) == 0 && (at == name || !isalnum((unsigned char)at[-1])) && !isalnum((unsigned char)at[length])) {
            return true;
        }
    }
    return false;
}

const game_system_t *game_type_get_folder_system (const char *name) {
    // Without an extension it is another system. The longer names come later, and the last one counts.
    static const struct { const char *name, *file; } others[] = {
        { "Famicom", ".nes" }, { "Super NES", ".sfc" }, { "Super Famicom", ".sfc" }, { "Gameboy", ".gb" }, { "Gameboy Color", ".gbc" }, { "Game Boy Advance", "" }, { "Gameboy Advance", "" }, { "Mega Drive", ".md" },
    };
    const game_system_t *found = NULL;
    for (size_t i = 0; i < SYSTEMS_COUNT; i++) {
        // "Game Boy Color" has "Game Boy" in it, and comes later.
        if (has_words(name, systems[i].name) || has_words(name, systems[i].short_name)) {
            found = &systems[i];
        }
    }
    for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++) {
        if (has_words(name, others[i].name)) {
            found = game_type_get_system(others[i].file);
        }
    }
    return found;
}

void game_type_add_system (const char *path, char *version, size_t size) {
    const game_system_t *system = game_type_get_system(path);
    if (system) {
        char old[48];
        snprintf(old, sizeof(old), "%s", version);
        snprintf(version, size, "%s%s%s", system->short_name, old[0] ? " " : "", old);
    }
}
