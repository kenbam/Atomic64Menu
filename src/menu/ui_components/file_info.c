/**
 * @file file_info.c
 * @brief Implementation of the file information UI component.
 * @ingroup ui_components
 */

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "../ui_components.h"
#include "../utils/fs.h"
#include "../fonts.h"
#include "../time_text.h"
#include "constants.h"

static const char *n64_rom_extensions[] = { "z64", "n64", "v64", "rom", NULL };
static const char *text_extensions[] = { "txt", NULL };
static const char *config_extensions[] = { "ini", "cfg", "yml", "yaml", "toml", NULL };
static const char *save_extensions[] = { "sav", "eep", "eeprom", "sra", "srm", "ram", "fla", "flashram", NULL };
static const char *game_boy_save_extensions[] = { "atomic", NULL };
static const char *patch_extensions[] = { "aps", "bps", "ips", "pps", "ups", "xdelta", NULL };
static const char *archive_extensions[] = { "zip", "rar", "7z", "tar", "gz", NULL };
static const char *image_extensions[] = { "png", "jpg", "gif", NULL };
static const char *music_extensions[] = { "mp3", "wav", "ogg", "wma", "flac", NULL };
static const char *controller_pak_extensions[] = { "mpk", "pak", NULL };
static const char *controller_pak_note_extensions[] = { "mpkn", "paknote", NULL };
static const char *emulator_extensions[] = { "nes", "sfc", "smc", "gb", "gbc", "sms", "gg", "sg", "chf", "gen", "smd", NULL };
static const char *cheat_extensions[] = {"cht", "cheats", "datel", "gameshark", NULL};

/**
 * @brief Format the file extension into a human-readable file type string.
 *
 * @param name The filename including the extension.
 * @param info Pointer to the file information structure (used for flags).
 * @return Constant string describing the file type.
 */
static const char *format_file_type(char *name, file_info_t *info) {
    if (info->directory) {
        return "Folder";
    } if (file_has_extensions(name, n64_rom_extensions)) {
        return "N64 game";
    } else if (file_has_extensions(name, text_extensions)) {
        return "Text file";
    } else if (file_has_extensions(name, config_extensions)) {
        return "Settings file";
    } else if (file_has_extensions(name, save_extensions)) {
        return "N64 save";
    } else if (file_has_extensions(name, game_boy_save_extensions)) {
        return "Game Boy save";
    } else if (file_has_extensions(name, patch_extensions)) {
        return "Mod for a game";
    } else if (file_has_extensions(name, archive_extensions)) {
        return "ZIP or other archive";
    } else if (file_has_extensions(name, image_extensions)) {
        return "Picture";
    } else if (file_has_extensions(name, music_extensions)) {
        return "Music";
    } else if (file_has_extensions(name, controller_pak_extensions)) {
        return "Controller Pak backup";
    } else if (file_has_extensions(name, controller_pak_note_extensions)) {
        return "Controller Pak save";
    } 
    else if (file_has_extensions(name, emulator_extensions)) {
        return "Game for another console";
    } else if (file_has_extensions(name, cheat_extensions)) {
        return "Cheats";
    }
    return "Unknown";
}

static void format_size (char *out, size_t out_len, uint32_t size) {
    if (size < 1024) {
        snprintf(out, out_len, "%lu bytes", (unsigned long)size);
    } else if (size < 1024 * 1024) {
        snprintf(out, out_len, "%lu KB", (unsigned long)((size + 1023) / 1024));
    } else {
        snprintf(out, out_len, "%.1f MB", size / (1024.0f * 1024.0f));
    }
}

/**
 * @brief Draw the file information UI component.
 *
 * @param filename Name of the file to display information for.
 * @param info Pointer to the file information structure.
 */
void ui_components_file_info_draw(char* filename, file_info_t *info) {
    if (!info) {
        return;
    }

    ui_components_title_draw(filename);

    char text[256];
    char size[24];
    char date[40];
    size_t length = snprintf(text, sizeof(text), "Type:      %s\n", format_file_type(filename, info));
    if (!info->directory) {
        format_size(size, sizeof(size), info->size);
        length += snprintf(text + length, sizeof(text) - length, "Size:      %s\n", size);
    }
    if (info->compressed > 0) {
        format_size(size, sizeof(size), info->compressed);
        length += snprintf(text + length, sizeof(text) - length, "Packed:    %s\n", size);
    }
    time_text_date(localtime(&info->mtime), true, date, sizeof(date));
    length += snprintf(text + length, sizeof(text) - length, "Changed:   %s\n", date);
    if (info->encrypted) {
        snprintf(text + length, sizeof(text) - length, "\nThis file has a password and can't be extracted.");
    } else if (!info->writeable) {
        snprintf(text + length, sizeof(text) - length, "\nThis file is write protected.");
    }

    ui_components_main_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\n\n%s", text);
}
