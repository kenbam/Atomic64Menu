/**
 * @file folder_list.c
 * @brief Reads the files of a folder, also before it is opened
 * @ingroup menu
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <libdragon.h>

#include "cart_load.h"
#include "folder_list.h"
#include "sound.h"
#include "utils/config_names.h"
#include "utils/fs.h"

#define PREPARED_MAX    (2000)      // More would take too much memory for a folder that may not be opened
#define AUDIO_US        (5000)

static const char *archive_extensions[] = { "zip", NULL };
static const char *cheat_extensions[] = { "cht", "cheats", "datel", "gameshark", NULL };
static const char *disk_extensions[] = { "ndd", NULL };
static const char *emulator_extensions[] = { "nes", "sfc", "smc", "gb", "gbc", "sms", "gg", "sg", "chf", NULL };
static const char *image_extensions[] = { "png", NULL };
static const char *music_extensions[] = { "mp3", "wav64", NULL };
static const char *n64_rom_extensions[] = { "z64", "n64", "v64", "rom", NULL };
static const char *patch_extensions[] = { "bps", "ips", "aps", "ups", "xdelta", NULL };
static const char *playlist_extensions[] = { "m3u", "m3u8", NULL };
// TODO: "eep", "sra", "srm", "fla" could be used if transfered from different flashcarts.
static const char *save_extensions[] = { "sav", NULL };
static const char *text_extensions[] = { "txt", "ini", "yml", "yaml", NULL };

static const struct {
    const char **extensions;
    entry_type_t type;
} file_types[] = {
    { n64_rom_extensions, ENTRY_TYPE_ROM },
    { disk_extensions, ENTRY_TYPE_DISK },
    { patch_extensions, ENTRY_TYPE_ROM_PATCH },
    { cheat_extensions, ENTRY_TYPE_ROM_CHEAT },
    { emulator_extensions, ENTRY_TYPE_EMULATOR },
    { save_extensions, ENTRY_TYPE_SAVE },
    { image_extensions, ENTRY_TYPE_IMAGE },
    { text_extensions, ENTRY_TYPE_TEXT },
    { music_extensions, ENTRY_TYPE_MUSIC },
    { archive_extensions, ENTRY_TYPE_ARCHIVE },
    { playlist_extensions, ENTRY_TYPE_PLAYLIST },
};

static const char *hidden_in_root[] = {
    "menu.bin",
    "menu",
    "N64FlashcartMenu.n64",     // The menu that this one is based on
    "ED64",
    "ED64P",
    "sc64menu.n64",
    // Windows garbage
    "System Volume Information",
    // macOS garbage
    ".fseventsd",
    ".Spotlight-V100",
    ".Trashes",
    ".VolumeIcon.icns",
    ".metadata_never_index",
    NULL,
};

static const char *hidden_everywhere[] = {
    "desktop.ini", // Windows Explorer settings
    "Thumbs.db",   // Windows Explorer thumbnails
    ".DS_Store",   // macOS Finder settings
    NULL,
};

static struct {
    char *path;         // NULL when there is nothing
    bool is_root;
    bool show_protected;
    bool show_saves;
    enum { READING, COMPLETE, FAILED } state;
    dir_t info;         // Open while reading
    int names;
    entry_t *list;
    name_block_t *file_names;
    int32_t count;
    int32_t capacity;
} folder;

static struct { uint32_t path; int32_t count; } counts[32];     // The last ones, in a circle
static int next_count = 0;

static uint32_t hash_path (const char *path) {
    uint32_t hash = 2166136261u;
    while (*path) {
        hash = (hash ^ (uint8_t)*path++) * 16777619u;
    }
    return hash;
}

static void remember_count (void) {
    uint32_t path = hash_path(folder.path);
    int at = next_count;
    for (int i = 0; i < (int)(sizeof(counts) / sizeof(counts[0])); i++) {
        at = counts[i].path == path ? i : at;
    }
    if (at == next_count) {
        next_count = (next_count + 1) % (sizeof(counts) / sizeof(counts[0]));
    }
    counts[at].path = path;
    counts[at].count = folder.count;
}

int32_t folder_list_get_count (const char *path) {
    uint32_t hash = hash_path(path);
    for (int i = 0; i < (int)(sizeof(counts) / sizeof(counts[0])); i++) {
        if (counts[i].path == hash) {
            return counts[i].count;
        }
    }
    return -1;
}

static bool is_in (const char *name, const char *names[]) {
    for (; *names; names++) {
        if (strcmp(name, *names) == 0) {
            return true;
        }
    }
    return false;
}

static bool has_ending (const char *name, const char *ending) {
    size_t length = strlen(name);
    size_t ending_length = strlen(ending);
    return length >= ending_length && strcasecmp(name + length - ending_length, ending) == 0;
}

static bool is_hidden (const char *name) {
    if (is_macos_leftover(name)) {
        return true;
    }
    if (!folder.show_protected && (is_in(name, hidden_everywhere) || (folder.is_root && is_in(name, hidden_in_root)))) {
        return true;
    }
    if (!folder.show_saves && strcmp(name, SAVE_DIRECTORY_NAME) == 0) {
        return true;
    }
    // Settings and cheats of a game
    return folder.info.d_type != DT_DIR && (has_ending(name, ".ini") || has_ending(name, ".datel.txt"));
}

static entry_type_t get_type (char *name) {
    if (folder.info.d_type == DT_DIR) {
        return ENTRY_TYPE_DIR;
    }
    for (size_t i = 0; i < sizeof(file_types) / sizeof(file_types[0]); i++) {
        if (file_has_extensions(name, file_types[i].extensions)) {
            return file_types[i].type;
        }
    }
    return ENTRY_TYPE_OTHER;
}

static bool add_file (void) {
    if (folder.count == folder.capacity) {
        int32_t capacity = folder.capacity ? folder.capacity * 2 : 16;
        entry_t *list = (capacity <= FOLDER_ENTRIES_MAX) ? realloc(folder.list, capacity * sizeof(entry_t)) : NULL;
        if (!list) {
            return false;
        }
        folder.list = list;
        folder.capacity = capacity;
    }
    char *name = name_blocks_add(&folder.file_names, folder.info.d_name);
    if (!name) {
        return false;
    }
    folder.list[folder.count] = (entry_t) {
        .name = name,
        .type = get_type(name),
        .size = folder.info.d_size,
        .index = folder.count,
    };
    folder.count++;
    return true;
}

static void free_entries (void) {
    name_blocks_free(&folder.file_names);
    free(folder.list);
    folder.list = NULL;
    folder.count = 0;
    folder.capacity = 0;
}

static void handle_result (int result) {
    if (result == 0) {
        config_names_add(folder.names, folder.info.d_name);
        if (!is_hidden(folder.info.d_name) && !add_file()) {
            directory_close((void *)folder.info.d_cookie);
            free_entries();
            folder.state = FAILED;
        }
    } else if (result == -1) {
        config_names_finish(folder.names);
        folder.state = COMPLETE;
        remember_count();
    } else {
        debugf("CARD folder %s failed after %d files: %s\n", folder.path, (int)folder.count, strerror(errno));
        if (folder.info.d_cookie) {
            directory_close((void *)folder.info.d_cookie);     // libdragon leaves it open after an error
        }
        free_entries();
        folder.state = FAILED;
    }
}

static bool is_same (const char *path, const settings_t *settings) {
    return folder.path && strcmp(folder.path, path) == 0 && folder.show_protected == settings->show_protected_entries
        && folder.show_saves == settings->show_saves_folder;
}

static void start (const char *path, const settings_t *settings) {
    folder_list_forget();
    folder.path = strdup(path);
    if (!folder.path) {
        return;
    }
    folder.is_root = strcmp(strip_fs_prefix(folder.path), "/") == 0;
    folder.show_protected = settings->show_protected_entries;
    folder.show_saves = settings->show_saves_folder;
    folder.names = config_names_start(path);
    folder.state = READING;
    handle_result(dir_findfirst(path, &folder.info));
}

bool folder_list_prepare (const char *path, const settings_t *settings, uint32_t us) {
    uint64_t started = get_ticks_us();
    if (!is_same(path, settings)) {
        start(path, settings);
    }
    while (folder.path && folder.state == READING && folder.count < PREPARED_MAX && get_ticks_us() - started < us) {
        handle_result(dir_findnext(path, &folder.info));
    }
    return !folder.path || folder.state != READING || folder.count >= PREPARED_MAX;
}

bool folder_list_read (const char *path, const settings_t *settings, entry_t **list, name_block_t **names, int32_t *count) {
    if (!is_same(path, settings) || folder.state == FAILED) {
        start(path, settings);
    }
    uint64_t polled = get_ticks_us();
    while (folder.path && folder.state == READING) {
        handle_result(dir_findnext(path, &folder.info));
        if (get_ticks_us() - polled > AUDIO_US) {
            sound_poll_if_low();
            polled = get_ticks_us();
        }
    }
    bool ok = folder.path && folder.state == COMPLETE;
    if (ok) {
        *list = folder.list;
        *names = folder.file_names;
        *count = folder.count;
        folder.list = NULL;
        folder.file_names = NULL;
        folder.count = 0;
    }
    folder_list_forget();
    return ok;
}

void folder_list_forget (void) {
    if (folder.path && folder.state == READING) {
        directory_close((void *)folder.info.d_cookie);
    }
    free_entries();
    free(folder.path);
    memset(&folder, 0, sizeof(folder));
}
