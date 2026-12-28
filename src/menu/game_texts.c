/**
 * @file game_texts.c
 * @brief The texts about all games, from one file
 * @ingroup menu
 *
 * The file has a header, the games sorted by key, and their texts. All numbers are big endian.
 * The texts of a game are a checksum, and then a name, a zero, the text, a zero, and so on. Versions of a game can share them.
 */

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "game_texts.h"
#include "menu_paths.h"
#include "utils/fs.h"
#include "utils/hash.h"

#define PACK_FILE       MENU_DIR "/texts.pack"
#define MY_TEXTS        MENU_DIR "/my-texts"
#define PACK_MAGIC      (0x54585432)    /**< "TXT2" */
#define COMES_FIRST     (1)             /**< Before the files in menu/metadata */
#define MAX_GAMES       (8192)
#define MAX_GAME_SIZE   (64 * 1024)

typedef struct {
    uint32_t magic;
    uint32_t count;
    uint32_t checksum;      /**< Of the flags and the games */
    uint32_t flags;         /**< COMES_FIRST. The others are for the tools. */
} header_t;

/** The key is the four letters of the game code, or the check code of one exact ROM. */
typedef struct {
    uint64_t key;
    uint32_t offset;
    uint32_t size;          /**< Without the checksum */
} game_t;

_Static_assert(sizeof(game_t) == 16, "Same size as in the file");

struct game_texts_s {
    FILE *file;             /**< Until they are read */
    size_t size;
    // As in the file
    uint32_t checksum;
    char data[];
};

static game_t *games = NULL;
static int game_count = 0;
static bool comes_first = false;
static bool is_missing = false;     // Or damaged, so don't try again

static bool games_are_valid (const header_t *header, const game_t *entries) {
    uint32_t checksum = (FNV1A_32_OFFSET_BASIS ^ header->flags) * FNV1A_32_PRIME;
    const uint32_t *words = (const uint32_t *)entries;
    for (size_t i = 0; i < header->count * sizeof(game_t) / sizeof(*words); i++) {
        checksum = (checksum ^ words[i]) * FNV1A_32_PRIME;
    }
    return checksum == header->checksum;
}

/** Read the list of games the first time. After a read error, the next call tries again. */
static void load_games (FILE *file) {
    header_t header;
    if (fread(&header, sizeof(header), 1, file) != 1) {
        is_missing = feof(file);
        return;
    }
    if (header.magic != PACK_MAGIC || header.count == 0 || header.count > MAX_GAMES) {
        is_missing = true;
        return;
    }
    game_t *entries = malloc(header.count * sizeof(game_t));
    if (!entries) {
        return;
    }
    if (fread(entries, sizeof(game_t), header.count, file) == header.count) {
        if (games_are_valid(&header, entries)) {
            games = entries;
            game_count = header.count;
            comes_first = header.flags & COMES_FIRST;
            return;
        }
        is_missing = true;
    } else {
        is_missing = feof(file);
    }
    free(entries);
}

static const game_t *find_game (uint64_t key) {
    int first = 0;
    int end = game_count;
    while (first < end) {
        int middle = (first + end) / 2;
        if (games[middle].key < key) {
            first = middle + 1;
        } else {
            end = middle;
        }
    }
    return (first < game_count && games[first].key == key) ? &games[first] : NULL;
}

static uint64_t code_key (const char *code, char region) {
    return (uint32_t)(uint8_t)code[0] << 24 | (uint8_t)code[1] << 16 | (uint8_t)code[2] << 8 | (uint8_t)region;
}

static const game_t *find_other_region (const char *code) {
    bool is_homebrew = code[1] == 'E' && code[2] == 'D';    // These all have the same code
    const game_t *game = NULL;
    for (const char *region = "EPJUA"; !game && !is_homebrew && *region; region++) {
        game = find_game(code_key(code, *region));
    }
    return game;
}

static FILE *open_pack (const char *storage_prefix) {
    char path[GAME_TEXTS_PATH_SIZE];
    snprintf(path, sizeof(path), "%s%s", storage_prefix, PACK_FILE);
    errno = 0;
    FILE *file = fopen(path, "rb");
    if (file) {
        setbuf(file, NULL);
    } else {
        is_missing = errno == ENOENT;
    }
    return file;
}

void game_texts_init (const char *storage_prefix) {
    FILE *file = games || is_missing ? NULL : open_pack(storage_prefix);
    if (file) {
        load_games(file);
        fclose(file);
    }
}

static bool texts_are_valid (const game_texts_t *texts) {
    uint32_t checksum = FNV1A_32_OFFSET_BASIS;
    for (size_t i = 0; i < texts->size; i++) {
        checksum = (checksum ^ (uint8_t)texts->data[i]) * FNV1A_32_PRIME;
    }
    return checksum == texts->checksum && texts->data[texts->size - 1] == '\0';
}

/** Find the texts of a game in the pack. Returns NULL after an error. */
static game_texts_t *start (const char *storage_prefix, const game_t *game) {
    if (game->size < 2 || game->size > MAX_GAME_SIZE) {
        return NULL;
    }
    FILE *file = open_pack(storage_prefix);
    game_texts_t *texts = file ? malloc(sizeof(*texts) + game->size) : NULL;
    if (texts && fseek(file, game->offset, SEEK_SET) == 0) {
        texts->file = file;
        texts->size = game->size;
        return texts;
    }
    free(texts);
    if (file) {
        fclose(file);
    }
    return NULL;
}

void game_texts_free (game_texts_t *texts) {
    if (texts && texts->file) {
        fclose(texts->file);
    }
    free(texts);
}

bool game_texts_continue (game_texts_t **texts) {
    game_texts_t *it = *texts;
    if (!it) {
        return false;
    }
    if (it->file) {
        size_t size = sizeof(it->checksum) + it->size;
        bool is_read = fread(&it->checksum, 1, size, it->file) == size;
        fclose(it->file);
        it->file = NULL;
        if (is_read) {
            return true;
        }
    } else if (texts_are_valid(it)) {
        return false;
    }
    free(it);
    *texts = NULL;
    return false;
}

static bool has_my_texts (const char *storage_prefix) {
    static enum { UNKNOWN, MISSING, THERE } state = UNKNOWN;
    if (state == UNKNOWN) {
        char path[GAME_TEXTS_PATH_SIZE];
        snprintf(path, sizeof(path), "%s%s", storage_prefix, MY_TEXTS);
        state = directory_exists(path) ? THERE : file_is_missing(path) ? MISSING : UNKNOWN;
    }
    return state != MISSING;
}

bool game_texts_start (const char *storage_prefix, const char game_code[4], uint64_t check_code, game_texts_place_t place,
    char *directory, game_texts_t **texts) {
    const char *code = game_code;
    bool has_code = strnlen(code, 4) == 4;
    #define SET_DIRECTORY(format, ...) snprintf(directory, GAME_TEXTS_PATH_SIZE, "%s" format, storage_prefix, __VA_ARGS__)

    directory[0] = '\0';
    *texts = NULL;
    game_texts_init(storage_prefix);
    const game_t *game = NULL;
    switch (place) {
        case GAME_TEXTS_MY_ROM:
            if (has_my_texts(storage_prefix)) {
                SET_DIRECTORY(MY_TEXTS "/%016" PRIX64, check_code);
            }
            return true;
        case GAME_TEXTS_MY_GAME:
            if (has_code && has_my_texts(storage_prefix)) {
                SET_DIRECTORY(MY_TEXTS "/%.4s", code);
            }
            return true;
        case GAME_TEXTS_ROM:
            SET_DIRECTORY(MENU_DIR_METADATA "/rom/%016" PRIX64, check_code);
            game = find_game(check_code);
            break;
        case GAME_TEXTS_GAME:
            if (has_code) {
                SET_DIRECTORY(MENU_DIR_METADATA "/%c/%c/%c/%c", code[0], code[1], code[2], code[3]);
                game = find_game(code_key(code, code[3]));
            }
            break;
        case GAME_TEXTS_ALL_REGIONS:
            if (has_code) {
                SET_DIRECTORY(MENU_DIR_METADATA "/%c/%c/%c", code[0], code[1], code[2]);
                game = find_game(code_key(code, '\0'));
            }
            break;
        default:
            game = has_code ? find_other_region(code) : NULL;
            break;
    }
    if (game) {
        *texts = start(storage_prefix, game);
        if (comes_first) {
            directory[0] = '\0';
        }
    }
    bool is_known = games || is_missing;
    return is_known && (!game || *texts);
}

bool game_texts_open (const char *storage_prefix, const char game_code[4], uint64_t check_code, game_texts_place_t place,
    char *directory, game_texts_t **texts) {
    if (!game_texts_start(storage_prefix, game_code, check_code, place, directory, texts)) {
        return false;
    }
    bool has_texts = *texts;
    while (game_texts_continue(texts)) {
    }
    return !has_texts || *texts;
}

const char *game_texts_get (const game_texts_t *texts, const char *name) {
    size_t position = 0;
    while (texts && position < texts->size) {
        const char *found = &texts->data[position];
        position += strlen(found) + 1;
        if (position >= texts->size) {
            break;
        }
        const char *text = &texts->data[position];
        if (strcasecmp(found, name) == 0) {
            return text;
        }
        position += strlen(text) + 1;
    }
    return NULL;
}

/** Cut a text that didn't fit after its last whole line. */
static void cut_line (char *text) {
    char *end = strrchr(text, '\n');
    if (end) {
        *end = '\0';
    }
}

/** Returns false if the file doesn't exist. */
static bool read_file (const char *directory, const char *name, char *text, size_t size) {
    char path[GAME_TEXTS_PATH_SIZE + 32];
    snprintf(path, sizeof(path), "%s/%s", directory, name);
    FILE *file = directory[0] ? fopen(path, "rb") : NULL;
    if (!file) {
        return false;
    }
    setbuf(file, NULL);
    size_t length = fread(text, 1, size - 1, file);
    text[length] = '\0';
    if (length == size - 1 && fgetc(file) != EOF) {
        cut_line(text);
    }
    fclose(file);
    return true;
}

static bool has_ini (const char *directory) {
    char path[GAME_TEXTS_PATH_SIZE + 32];
    snprintf(path, sizeof(path), "%s/metadata.ini", directory);
    return directory[0] && file_exists(path);
}

bool game_text_read (const char *storage_prefix, const char game_code[4], uint64_t check_code, const char *name, char *text, size_t size) {
    text[0] = '\0';
    for (game_texts_place_t place = 0; place < GAME_TEXTS_PLACES; place++) {
        char directory[GAME_TEXTS_PATH_SIZE];
        game_texts_t *texts;
        if (!game_texts_open(storage_prefix, game_code, check_code, place, directory, &texts)) {
            return false;
        }
        bool found = read_file(directory, name, text, size);
        const char *packed = found ? NULL : game_texts_get(texts, name);
        if (packed) {
            found = true;
            if (strlcpy(text, packed, size) >= size) {
                cut_line(text);
            }
        }
        bool is_mine = place == GAME_TEXTS_MY_ROM || place == GAME_TEXTS_MY_GAME;
        bool is_known = !is_mine && !found && (game_texts_get(texts, "metadata.ini") || has_ini(directory));
        game_texts_free(texts);
        if (found || is_known) {
            break;
        }
    }
    return text[0] != '\0';
}
