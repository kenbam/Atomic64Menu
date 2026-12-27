/**
 * @file game_type.c
 * @brief What starts a game: the console, the disk drive or an emulator
 * @ingroup menu
 */

#include <stddef.h>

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
