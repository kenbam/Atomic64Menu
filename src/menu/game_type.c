/**
 * @file game_type.c
 * @brief What starts a game: the console, the disk drive or an emulator
 * @ingroup menu
 */

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "game_type.h"
#include "utils/fs.h"

bool game_type_is_rom (const char *path) {
    static const char *extensions[] = { "z64", "n64", "v64", "rom", NULL };
    return file_has_extensions((char *)path, extensions);
}

bool game_type_is_disk (const char *path) {
    static const char *extensions[] = { "ndd", NULL };
    return file_has_extensions((char *)path, extensions);
}

bool game_type_is_emulated (const char *path) {
    static const char *extensions[] = { "nes", "sfc", "smc", "gb", "gbc", "sms", "gg", "sg", "chf", NULL };
    return file_has_extensions((char *)path, extensions);
}

void game_type_add_system (const char *path, char *version, size_t size) {
    static const struct { const char *extension, *name; } systems[] = {
        { "nes", "NES" }, { "sfc", "SNES" }, { "smc", "SNES" }, { "gb", "GB" }, { "gbc", "GBC" },
        { "sms", "SMS" }, { "gg", "GG" }, { "sg", "SG-1000" }, { "chf", "Channel F" },
    };
    const char *extension = strrchr(path, '.');
    for (size_t i = 0; extension && i < sizeof(systems) / sizeof(systems[0]); i++) {
        if (strcasecmp(extension + 1, systems[i].extension) == 0) {
            char old[48];
            snprintf(old, sizeof(old), "%s", version);
            snprintf(version, size, "%s%s%s", systems[i].name, old[0] ? " " : "", old);
            return;
        }
    }
}
