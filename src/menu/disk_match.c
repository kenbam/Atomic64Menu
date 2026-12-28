/**
 * @file disk_match.c
 * @brief What a 64DD disk needs to run, worked out from its ID
 * @ingroup menu
 */

#include <ctype.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>

#include "disk_match.h"

#define GAMECUBE_VERSION    (0x0F)  // These have the same game code, but no 64DD support

/** Games with expansion disks. The disk ID starts with E, followed by the rest of the game code. */
static const struct {
    char code[3];
    const char *title;
    const char *words[3];   // Any of these in the file name
} known_games[] = {
    { "FZ", "F-Zero X", { "F-Zero", "FZero", "F Zero" } },
    { "ZL", "Zelda: Ocarina of Time", { "Zelda", "Ocarina" } },
    { "LB", "Mario Party", { "Mario Party", "MarioParty" } },
    { "DZ", "Dezaemon 3D", { "Dezaemon" } },
    { "PS", "Pocket Monsters Stadium", { "Pokemon Stadium", "Pocket Monsters", "Pokémon Stadium" } },
    { "P2", "Pocket Monsters Stadium 2", { "Pokemon Stadium", "Pocket Monsters", "Pokémon Stadium" } },
};

#define GAME_COUNT  (sizeof(known_games) / sizeof(known_games[0]))

/** Disks that ask for each other. The first letters of the IDs, in the order the button goes through them. */
static const struct {
    const char *first;
    const char *others[DISK_SET_MAX];
} sets[] = {
    { "DMP", { "DMT", "DMG", "DMB", "EFZ" } },
    { "DMT", { "DMP", "DMG", "DMB", "EFZ" } },
    { "DMG", { "DMP", "DMT", "DMB", "EFZ" } },
    { "DMB", { "DMP", "DMT", "DMG", "EFZ" } },
    { "DKK", { "DKD" } },
    { "DSC", { "DMP" } },
};

const disk_ipl_t *disk_match_ipl (disk_region_t region) {
    static const disk_ipl_t ipls[] = {
        [DISK_REGION_DEVELOPMENT] = { "development", "NDXJ0.n64", "NDXJ" },
        [DISK_REGION_JAPANESE] = { "Japanese", "NDDJ2.n64", "NDDJ" },
        [DISK_REGION_USA] = { "American", "NDDE0.n64", "NDDE" },
    };
    return &ipls[region];
}

int disk_match_ipl_version (const disk_ipl_t *ipl, const uint8_t *header) {
    static const uint8_t big_endian[] = { 0x80, 0x27, 0x07, 0x40 };
    if (memcmp(header, big_endian, sizeof(big_endian)) != 0 || memcmp(&header[0x3B], ipl->code, sizeof(ipl->code)) != 0) {
        return 0;
    }
    return header[0x3F] + 1;
}

static bool contains (const char *text, const char *word) {
    size_t length = strlen(word);
    int first = tolower((unsigned char)word[0]);
    for (; *text; text++) {
        // Calling strncasecmp for every letter is slow, and in some builds the two push each other out of the cache.
        if (tolower((unsigned char)*text) == first && strncasecmp(text, word, length) == 0) {
            return true;
        }
    }
    return false;
}

static int find_game (const char *code) {
    for (size_t i = 0; i < GAME_COUNT; i++) {
        if (memcmp(code, known_games[i].code, 2) == 0) {
            return i;
        }
    }
    return -1;
}

static bool is_dezaemon_prototype (const disk_info_t *disk) {
    return memcmp(disk->id, "DEZA", 4) == 0;
}

bool disk_match_game_code (const disk_info_t *disk, char code[5]) {
    if (is_dezaemon_prototype(disk)) {
        strcpy(code, "CDZJ");
        return true;
    }

    char kind = disk->id[0];
    // The disks of the Pokémon games use the letters after E as well.
    bool is_pokemon = disk->id[1] == 'P' && (disk->id[2] == 'S' || disk->id[2] == '2');
    if (kind != 'E' && !(is_pokemon && kind > 'E' && kind <= 'Z')) {
        return false;
    }

    // Games only accept disks of their own region, whatever the ID says. A development drive has none.
    char region = disk->region == DISK_REGION_JAPANESE ? 'J' : disk->region == DISK_REGION_USA ? 'E' : disk->id[3];
    code[0] = 'C';
    code[1] = disk->id[1];
    code[2] = disk->id[2];
    code[3] = region;
    code[4] = '\0';
    return true;
}

const char *disk_match_game_title (const char *game_code) {
    int game = game_code[0] == 'C' ? find_game(&game_code[1]) : -1;
    return game < 0 ? NULL : known_games[game].title;
}

bool disk_match_name_is_likely (const char *file_name) {
    for (size_t i = 0; i < GAME_COUNT; i++) {
        for (size_t j = 0; j < sizeof(known_games[i].words) / sizeof(known_games[i].words[0]) && known_games[i].words[j]; j++) {
            if (contains(file_name, known_games[i].words[j])) {
                return true;
            }
        }
    }
    return false;
}

int disk_match_folder_priority (const char *folder) {
    const char *slash = strrchr(folder, '/');
    if (disk_match_name_is_likely(slash ? slash + 1 : folder)) {
        return 3;
    }
    return contains(folder, "64DD") ? 2 : contains(folder, "64") ? 1 : 0;
}

int disk_match_game_score (const disk_info_t *disk, const char game_code[4], uint8_t version, int64_t size, const char *file_name) {
    char wanted[5];
    if (!disk_match_game_code(disk, wanted) || memcmp(wanted, game_code, 3) != 0) {
        return 0;
    }
    bool same_region = wanted[3] == game_code[3];
    if (!same_region && !is_dezaemon_prototype(disk)) {
        return 0;
    }
    // Conversions of a disk to a cartridge use the game code of the game, but are far larger.
    if (size > DISK_GAME_MAX_SIZE || version == GAMECUBE_VERSION) {
        return 0;
    }

    int score = DISK_GAME_SCORE_PERFECT;
    if (!same_region) {
        score -= 40;
    }
    if (contains(file_name, "hack")) {
        score -= 20;
    }
    // [!] marks a good copy, other brackets a changed one.
    const char *bracket = strchr(file_name, '[');
    if (bracket && strncmp(bracket, "[!]", 3) != 0) {
        score -= 10;
    }
    return score;
}

bool disk_match_has_set (const disk_info_t *disk) {
    for (size_t i = 0; i < sizeof(sets) / sizeof(sets[0]); i++) {
        if (memcmp(disk->id, sets[i].first, 3) == 0) {
            return true;
        }
    }
    return false;
}

static const char *name_of (const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

/** The part of the name from the first bracket on, with region, translation and so on. */
static const char *tags_of (const char *path) {
    const char *name = name_of(path);
    const char *tags = strpbrk(name, "([");
    return tags ? tags : strrchr(name, '.');
}

int disk_match_set_score (const disk_info_t *disk, const char *path, const disk_info_t *other, const char *other_path, int *position) {
    *position = 0;
    if (other->region != disk->region || strcmp(path, other_path) == 0) {
        return 0;
    }
    for (size_t i = 0; i < sizeof(sets) / sizeof(sets[0]); i++) {
        if (memcmp(disk->id, sets[i].first, 3) != 0) {
            continue;
        }
        for (int j = 0; j < DISK_SET_MAX && sets[i].others[j]; j++) {
            if (memcmp(other->id, sets[i].others[j], 3) == 0) {
                *position = j + 1;
            }
        }
    }
    if (*position == 0) {
        return 0;
    }

    // Translated disks go with translated ones, and they are usually in the same folder.
    int score = 1;
    size_t folder = name_of(path) - path;
    if (folder == (size_t)(name_of(other_path) - other_path) && strncmp(path, other_path, folder) == 0) {
        score += 4;
    }
    const char *tags = tags_of(path);
    const char *other_tags = tags_of(other_path);
    if (tags && other_tags && strcasecmp(tags, other_tags) == 0) {
        score += 2;
    }
    if (tags && other_tags && contains(tags, "[T-") == contains(other_tags, "[T-")) {
        score += 1;
    }
    return score;
}
