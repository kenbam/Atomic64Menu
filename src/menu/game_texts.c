/**
 * @file game_texts.c
 * @brief The texts about all games, from one file
 * @ingroup menu
 *
 * The file has a header, the games sorted by key, and their texts. All numbers are big endian.
 * The texts of a game are a name, a zero, the text, a zero, and so on. Versions of a game can share them.
 */

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "game_texts.h"
#include "menu_paths.h"
#include "utils/hash.h"

#define PACK_FILE       "menu/texts.pack"
#define PACK_MAGIC      (0x54585431)    /**< "TXT1" */
#define MAX_GAMES       (8192)
#define MAX_GAME_SIZE   (64 * 1024)
#define PATH_SIZE       (128)

typedef struct {
    uint32_t magic;
    uint32_t count;
    uint32_t checksum;      /**< Of the games */
    uint32_t reserved;
} header_t;

/** The key is the four letters of the game code, or the check code of one exact ROM. */
typedef struct {
    uint64_t key;
    uint32_t offset;
    uint32_t size;
} game_t;

_Static_assert(sizeof(game_t) == 16, "Same size as in the file");

struct game_texts_s {
    size_t size;
    char data[];
};

static game_t *games = NULL;
static int game_count = 0;
static bool is_missing = false;     // Or damaged, so don't try again

static bool games_are_valid (const header_t *header, const game_t *entries) {
    uint32_t checksum = FNV1A_32_OFFSET_BASIS;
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

static const game_t *find_code (const char *code) {
    const game_t *game = find_game(code_key(code, code[3]));
    bool is_homebrew = code[1] == 'E' && code[2] == 'D';    // These all have the same code
    for (const char *region = "EPJUA"; !game && code[3] && !is_homebrew && *region; region++) {
        game = find_game(code_key(code, *region));
    }
    return game;
}

static game_texts_t *load (const char *storage_prefix, const char *code, uint64_t check_code) {
    if (is_missing) {
        return NULL;
    }
    char path[PATH_SIZE];
    const game_t *game = NULL;
    if (games && !(game = code ? find_code(code) : find_game(check_code))) {
        return NULL;
    }
    snprintf(path, sizeof(path), "%s%s", storage_prefix, PACK_FILE);
    errno = 0;
    FILE *file = fopen(path, "rb");
    if (!file) {
        is_missing = errno == ENOENT;
        return NULL;
    }
    setbuf(file, NULL);
    if (!games) {
        load_games(file);
        game = code ? find_code(code) : find_game(check_code);
    }

    game_texts_t *texts = NULL;
    if (game && game->size >= 2 && game->size <= MAX_GAME_SIZE) {
        texts = malloc(sizeof(*texts) + game->size);
    }
    if (texts) {
        texts->size = game->size;
        if (fseek(file, game->offset, SEEK_SET) != 0 || fread(texts->data, 1, game->size, file) != game->size
            || texts->data[game->size - 1] != '\0') {
            free(texts);
            texts = NULL;
        }
    }
    fclose(file);
    return texts;
}

game_texts_t *game_texts_load (const char *storage_prefix, const char game_code[4]) {
    return load(storage_prefix, game_code, 0);
}

game_texts_t *game_texts_load_own (const char *storage_prefix, uint64_t check_code) {
    return load(storage_prefix, NULL, check_code);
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
static bool read_file (const char *path, char *text, size_t size) {
    FILE *file = fopen(path, "rb");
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

static bool copy_text (game_texts_t *texts, const char *name, char *text, size_t size) {
    const char *found = game_texts_get(texts, name);
    if (found && strlcpy(text, found, size) >= size) {
        cut_line(text);
    }
    free(texts);
    return found != NULL;
}

bool game_text_read (const char *storage_prefix, const char game_code[4], uint64_t check_code, const char *name, char *text, size_t size) {
    char path[PATH_SIZE];
    text[0] = '\0';
    snprintf(path, sizeof(path), "%s" MENU_DIR_METADATA "/rom/%016" PRIX64 "/%s", storage_prefix, check_code, name);
    bool found = read_file(path, text, size) || copy_text(game_texts_load_own(storage_prefix, check_code), name, text, size);
    if (!found && game_code[0] && game_code[1] && game_code[2] && game_code[3]) {
        snprintf(path, sizeof(path), "%s" MENU_DIR_METADATA "/%c/%c/%c/%c/%s", storage_prefix, game_code[0], game_code[1], game_code[2], game_code[3], name);
        found = read_file(path, text, size) || copy_text(game_texts_load(storage_prefix, game_code), name, text, size);
    }
    return found && text[0] != '\0';
}
