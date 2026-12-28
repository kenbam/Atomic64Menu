/**
 * @file library_maker.c
 * @brief Adds new games to the library, and writes it to the card
 * @ingroup menu
 */

#include <ctype.h>
#include <errno.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <libdragon.h>

#include "card_space.h"
#include "flashcart/sector_cache.h"
#include "game_name.h"
#include "game_type.h"
#include "library_check.h"
#include "library_index.h"
#include "library_maker.h"
#include "path.h"
#include "rom_byte_order.h"
#include "sound.h"
#include "utils/hash.h"
#include "utils/memory.h"
#include "utils/safe_file.h"

#define GAMES_MAGIC         (0x47414D31)    // "GAM1"
#define KNOWN_MAX           (4096)
#define KNOWN_TEXTS_MAX     (512 * 1024)
#define KNOWN_SIMILAR       (32)
#define NO_GAMES_STAMP      (1)             // For games that were added without games.idx
#define READ_SIZE           (341 * 48)      // In one frame, as WRITE_SIZE. Whole games.
#define KNOWN_TEXT_MAX      (256)
#define WRITE_SIZE          (4 * 1024)
#define SECTOR_SIZE         (512)
#define TEXT_SIZE_MAX       (WRITE_SIZE / 2)
#define ROM_START_SIZE      (4096)          // A read of this size doesn't go through the cache of the directories
#define ROM_HEADER_USED     (64)
#define DISK_CODE_OFFSET    (0x43670)
#define SAVE_EVERY          (64)            // New games, and as many as were there before. After less, the next start looks at them again.
#define STEP_GAMES          (16)            // In one step of what only needs the CPU
#define SUGGEST_HACK        (4)
#define SUGGEST_ONE_LIST    (16)            // With more, at least two playlists recommend it


/* What is known about all games. The same as in tools/library/games_index.py. */

typedef struct {
    uint32_t magic;
    uint16_t count;
    uint16_t group_count;
    uint32_t text_size;
    uint32_t checksum;
} known_header_t;

typedef struct {
    uint64_t key;           // The game code, or the check code of one ROM
    uint32_t title;
    uint32_t hook;
    uint32_t shown_genres;
    uint32_t developer;
    uint32_t genres;
    uint32_t publisher;
    uint32_t series;
    uint16_t year;
    uint16_t group;         // The versions of a game
    uint8_t month;
    uint8_t day;
    uint8_t players_min;
    uint8_t players_max;
    uint8_t suggest;
    uint8_t flags;
    uint16_t unused;
} known_t;

_Static_assert(sizeof(known_t) == 48, "Same size as in the file");

/** Only the keys are in memory. The rest is 100 KB, too much for a console with 4 MB while music plays. */
static struct {
    known_header_t header;  // All zeros without a good file
    FILE *file;
    uint64_t *keys;         // Sorted
    uint8_t *buffer;        // While the whole file is read once, to check it
    uint32_t checksum;
    size_t position;
    bool is_good;
} known;

typedef enum {
    WORK_NONE,
    WORK_LOOK_FOR_KNOWN,
    WORK_READ_KNOWN,
    WORK_PREPARE,
    WORK_ADD,
    WORK_GROUP_KNOWN,
    WORK_GROUP_OTHERS,
    WORK_FIND_BEST,
    WORK_SET_BEST,
    WORK_SET_SIMILAR,
    WORK_PREPARE_SAVE,
    WORK_PLACE_TEXTS,
    WORK_OPEN_FILE,
    WORK_WRITE,
    WORK_WRITE_HEADER,
    WORK_READ_BACK,
    WORK_CLOSE_FILE,
    WORK_REPLACE_FILE,
} work_t;

static struct {
    char path[64];
    char known_path[64];
    size_t prefix_length;
    bool prepared;          // library_index_add_text() can be used
    bool changed;           // The file on the card is not up to date
    int new_count;
    bool finishing;
    bool keeps_suggest;     // The library has games with LIBRARY_KEEP_SUGGEST
    uint32_t failures;      // Of the card, at the start
    int unsaved;            // Games
    bool has_found;         // `found` has to be added
    bool no_memory;
    bool known_failed;      // games.idx could not be read again, or is another file now. Nothing is saved then.
    bool is_full;           // library_index_is_full()
    bool has_old_texts;     // Of games that got new ones. They count until the next start.
    bool is_too_long;       // The list, to save it. The one on the card stays.

    work_t work;
    FILE *file;
    size_t position;
    int next;               // Game to go on with
    int waited;
} maker;

/** The file to add. */
static struct {
    char path[512];
    const directory_t *directory;
    uint32_t sector;
    int64_t size;
    uint32_t time;
    int game;               // Its number, or -1
    bool same_file;         // The library has its codes
} found;

/** While the versions of each game are put together. */
static struct {
    uint16_t *leader;       // Of each game, the first version that was found
    uint16_t *best;         // Of the versions with this leader
    uint16_t *of_group;     // The best version of each group in games.idx
    uint16_t *of_title;     // Hash table
    uint32_t title_slots;   // A power of 2
} versions;

/** While the file is written. */
static struct {
    uint16_t *place;        // Of each game in the file
    uint32_t *text_place;   // Of each text, by library_index_find_text()
    int count;
    uint32_t text_size;
    uint8_t *buffer;
    size_t used;
    bool has_header;        // It is written
    uint32_t checksum;
    uint32_t read_checksum;
    int part;               // Games, facts and texts
    int text;               // Of the game `maker.next`
    uint32_t text_position;
} saving;

/* Reading games.idx */

static void forget_known (void) {
    if (known.file) {
        fclose(known.file);
    }
    free(known.keys);
    free(known.buffer);
    memset(&known, 0, sizeof(known));
}

/** Opens the file and reads its header, which says whether it is another one than before. */
static bool open_known (void) {
    known_header_t *header = &known.header;
    known.file = fopen(maker.known_path, "rb");
    if (known.file) {
        setbuf(known.file, NULL);
        if (fread(header, sizeof(*header), 1, known.file) == 1
            && header->magic == GAMES_MAGIC && header->count > 0 && header->count <= KNOWN_MAX && header->group_count > 0 && header->group_count <= header->count
            && header->text_size > 0 && header->text_size <= KNOWN_TEXTS_MAX && header->text_size % sizeof(uint32_t) == 0) {
            return true;
        }
    }
    forget_known();
    return false;
}

static bool known_game_is_valid (const known_t *game) {
    uint32_t text_size = known.header.text_size;
    return game->title < text_size && game->hook < text_size && game->shown_genres < text_size && game->developer < text_size
        && game->genres < text_size && game->publisher < text_size && game->series < text_size
        && game->group < known.header.group_count && game->month <= 12 && game->day <= 31;
}

/** The next part, to check it and to get the keys. Returns true if there is more to read. Without the file, games only get a title. */
static bool read_known (void) {
    if (!known.file && !open_known()) {
        return false;
    }
    const known_header_t *header = &known.header;
    if (!known.buffer) {
        size_t keys_size = header->count * sizeof(known.keys[0]);
        bool has_room = library_index_has_room(keys_size + READ_SIZE);
        known.keys = has_room ? malloc(keys_size) : NULL;
        known.buffer = has_room ? malloc(READ_SIZE) : NULL;
        known.checksum = FNV1A_32_OFFSET_BASIS;
        if (!known.keys || !known.buffer) {
            maker.no_memory = true;
            forget_known();
            return false;
        }
    }
    size_t size = header->count * sizeof(known_t) + header->group_count * KNOWN_SIMILAR * sizeof(uint16_t) + header->text_size;
    size_t part = size - known.position < READ_SIZE ? size - known.position : READ_SIZE;
    bool ok = fread(known.buffer, 1, part, known.file) == part;
    const known_t *games = (const known_t *)known.buffer;
    size_t first = known.position / sizeof(known_t);
    for (size_t i = 0; ok && first + i < header->count && i < READ_SIZE / sizeof(known_t); i++) {
        known.keys[first + i] = games[i].key;
        ok = known_game_is_valid(&games[i]);
    }
    known.checksum = library_index_add_checksum(known.checksum, (const uint32_t *)known.buffer, part / sizeof(uint32_t));
    known.position += part;
    bool is_last = known.position == size;
    if (!ok || (is_last && (known.checksum != header->checksum || known.buffer[part - 1] != '\0'))) {
        forget_known();
        return false;
    }
    if (is_last) {
        free(known.buffer);
        known.buffer = NULL;
        known.is_good = true;
    }
    return !is_last;
}

/** After the header */
static bool read_from_known (size_t offset, void *data, size_t size) {
    maker.known_failed = maker.known_failed || fseek(known.file, sizeof(known.header) + offset, SEEK_SET) != 0 || fread(data, 1, size, known.file) != size;
    return !maker.known_failed;
}

static bool find_known (uint64_t key, known_t *game) {
    int first = 0;
    int end = known.is_good ? known.header.count : 0;
    while (first < end) {
        int middle = (first + end) / 2;
        if (known.keys[middle] == key) {
            bool ok = read_from_known(middle * sizeof(*game), game, sizeof(*game)) && game->key == key && known_game_is_valid(game);
            maker.known_failed |= !ok;
            return ok;
        }
        if (known.keys[middle] < key) {
            first = middle + 1;
        } else {
            end = middle;
        }
    }
    return false;
}

/** What games.idx says about a game on the card. */
typedef struct {
    bool has_rom, has_game;
    known_t rom;            // This exact ROM
    known_t game;           // Its game code
    bool is_hack;           // Its folder has games with the code of another one
    bool is_alone;          // It has no other versions
} source_t;

static bool is_in_hacks (const char *path) {
    static const char *names[] = { "aftermarket", "hacks", "homebrew" };
    const char *end = strrchr(path, '/');
    for (int i = 0; end && i < 3; i++) {
        size_t length = strlen(names[i]);
        for (const char *c = path; c + length <= end; c++) {
            if (strncasecmp(c, names[i], length) == 0) {
                return true;
            }
        }
    }
    return false;
}

static source_t find_source (const char *path, const char code[4], uint64_t check_code) {
    bool is_homebrew = code[1] == 'E' && code[2] == 'D';        // Instead of a code of its own
    source_t source = { .is_hack = is_in_hacks(path) };
    source.has_rom = check_code >> 32 && find_known(check_code, &source.rom);
    source.is_alone = source.is_hack || is_homebrew;
    bool has_code = !is_homebrew;
    for (int i = 0; i < 4; i++) {
        has_code = has_code && isalnum((unsigned char)code[i]);
    }
    const char regions[] = { code[3], 'E', 'P', 'J', 'U', 'A' };
    for (size_t i = 0; has_code && !source.has_game && i < sizeof(regions); i++) {
        const uint8_t letters[] = { code[0], code[1], code[2], regions[i] };
        source.has_game = find_known((uint32_t)letters[0] << 24 | letters[1] << 16 | letters[2] << 8 | letters[3], &source.game);
    }
    return source;
}

static source_t get_source (int game) {
    const library_game_t *info = library_index_get(game);
    return find_source(library_index_text(info->path), info->game_code, info->check_code);
}

/* Adding a file */

static bool read_file (uint32_t offset, void *data, size_t size) {
    char path[sizeof(maker.path) + sizeof(found.path)];
    snprintf(path, sizeof(path), "%.*s%s", (int)maker.prefix_length, maker.path, found.path);
    FILE *file = fopen(path, "rb");
    if (!file) {
        maker.no_memory |= errno == ENOMEM;
        return false;
    }
    setbuf(file, NULL);
    bool ok = fseek(file, offset, SEEK_SET) == 0 && fread(data, 1, size, file) == size;
    fclose(file);
    return ok;
}

static bool read_disk_code (char code[4]) {
    if (found.size >= DISK_CODE_OFFSET + 4 && !read_file(DISK_CODE_OFFSET, code, 4)) {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        if (!isalnum((unsigned char)code[i])) {
            memset(code, 0, 4);
        }
    }
    return true;
}

static bool read_rom_codes (library_game_t *game) {
    uint8_t *start = memalign(16, ROM_START_SIZE);
    if (!start) {
        maker.no_memory = true;
        return false;
    }
    size_t used = found.size < ROM_HEADER_USED ? found.size : ROM_HEADER_USED;
    bool ok = used == 0 || (found.sector && directory_read_start(found.directory, found.sector, start, ROM_START_SIZE)) || read_file(0, start, used);
    if (ok) {
        memset(&start[used], 0, ROM_HEADER_USED - used);
        rom_byte_order_fix(start, ROM_HEADER_USED);
        for (int i = 0; i < 8; i++) {
            game->check_code = game->check_code << 8 | start[0x10 + i];
        }
        memcpy(game->game_code, &start[0x3B], sizeof(game->game_code));
    }
    free(start);
    return ok;
}

static uint32_t keep_text (uint32_t offset) {
    char text[KNOWN_TEXT_MAX];
    size_t left = known.header.text_size - offset, size = left < sizeof(text) ? left : sizeof(text);
    size_t start = (known.header.count * sizeof(known_t)) + (known.header.group_count * KNOWN_SIMILAR * sizeof(uint16_t));
    if (offset == 0 || !read_from_known(start + offset, text, size)) {
        return 0;
    }
    text[size - 1] = '\0';
    return library_index_add_text(text);
}

/** Everything but the versions and the similar games. Returns false without memory. */
static bool describe (library_game_t *game, library_facts_t *facts, const char *path, const source_t *source) {
    // A hack shares the kind of game with its original, but not the title.
    const known_t *own = source->has_rom ? &source->rom : source->has_game && !source->is_hack ? &source->game : NULL;
    const known_t *kind = source->has_rom ? &source->rom : source->has_game ? &source->game : NULL;

    if (own) {
        game->title = keep_text(own->title);
        game->hook = keep_text(own->hook);
        game->developer = keep_text(own->developer);
        facts->publisher = keep_text(own->publisher);
    } else {
        char title[GAME_NAME_LENGTH];
        const char *slash = strrchr(path, '/');
        game_name_from_file(slash ? slash + 1 : path, title, sizeof(title));
        game->title = library_index_add_text(title);
        game->hook = game->developer = facts->publisher = 0;
    }
    game->year = own ? own->year : 0;
    game->genres = kind ? keep_text(kind->shown_genres) : 0;
    game->players_min = kind ? kind->players_min : 0;
    game->players_max = kind ? kind->players_max : 0;
    facts->genres = kind ? keep_text(kind->genres) : 0;
    facts->series = kind ? keep_text(kind->series) : 0;
    facts->month = own ? own->month : 0;
    facts->day = own ? own->day : 0;
    facts->flags = (facts->flags & LIBRARY_KEEP_SUGGEST) | (own ? own->flags & LIBRARY_DEVELOPER_UNKNOWN : LIBRARY_DEVELOPER_UNKNOWN);
    facts->games_stamp = known.is_good ? known.header.checksum : NO_GAMES_STAMP;

    uint32_t offsets[] = { game->title, game->hook, game->genres, game->developer, facts->genres, facts->publisher, facts->series };
    for (size_t i = 0; i < sizeof(offsets) / sizeof(offsets[0]); i++) {
        if (offsets[i] == LIBRARY_NO_TEXT) {
            return false;
        }
    }
    return true;
}

/** The versions say more about it later. `best` is the one to suggest. */
static uint8_t get_suggest (const source_t *source, bool best_is_readable) {
    const known_t *kind = source->has_game ? &source->game : source->has_rom ? &source->rom : NULL;
    if (!kind || source->is_alone) {
        return kind ? SUGGEST_HACK : 0;
    }
    return best_is_readable || kind->suggest > SUGGEST_ONE_LIST ? kind->suggest : 0;
}

typedef struct {
    bool is_disk;
    int region;             // 0 is the best. 3 is a language that most can't read.
    bool is_beta;
    char revision[8];
} version_t;

static version_t get_version (const library_game_t *info, const char *path) {
    const char *slash = strrchr(path, '/');
    char name[256];
    strlcpy(name, slash ? slash + 1 : path, sizeof(name));
    char *dot = strrchr(name, '.');
    if (dot && dot != name) {
        *dot = '\0';
    }
    const char *tags = &name[strcspn(name, "([")];
    char region = info->game_code[3];
    version_t version = {
        .is_disk = info->is_disk,
        .region = strstr(tags, "USA") || region == 'E' ? 0 : strstr(tags, "T-En") ? 1 : strstr(tags, "Europe") || region == 'P' ? 2 : 3,
        .is_beta = strstr(tags, "(Beta)") || strstr(tags, "(Demo)"),
    };
    for (const char *tag = strstr(tags, "(Rev "); tag && !version.revision[0]; tag = strstr(tag + 1, "(Rev ")) {
        size_t length = strspn(&tag[5], "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_abcdefghijklmnopqrstuvwxyz");
        if (length > 0 && length < sizeof(version.revision) && tag[5 + length] == ')') {
            memcpy(version.revision, &tag[5], length);
        }
    }
    return version;
}

static version_t get_version_of (int game) {
    const library_game_t *info = library_index_get(game);
    return get_version(info, library_index_text(info->path));
}

/** A game that was moved or renamed keeps what the player's own playlists said about it. */
static bool copy_suggest (library_game_t *game) {
    int before = maker.keeps_suggest ? library_index_find("", game->check_code) : -1;
    if (before < 0 || !(library_index_change_facts(before)->flags & LIBRARY_KEEP_SUGGEST)) {
        return false;
    }
    game->suggest = library_index_get(before)->suggest;
    return true;
}

static bool has_memory (void) {
    if (found.game >= 0) {
        return library_index_has_room(0);   // The number of games stays, and so may its old texts
    }
    return !library_index_is_full() && (library_index_all_count() % STEP_GAMES != 0 || library_index_has_room(0));
}

static void add_found (void) {
    library_game_t game = { .key = path_make_key(found.path), .is_disk = game_type_is_disk(found.path) };
    library_facts_t facts = { 0 };
    if (found.game >= 0) {
        game = *library_index_get(found.game);
        facts = *library_index_change_facts(found.game);
    }
    facts.file_size = found.size;
    facts.file_time = found.time;

    if (!found.same_file) {
        library_game_t before = game;
        game.check_code = 0;
        memset(game.game_code, 0, sizeof(game.game_code));
        if (!(game.is_disk ? read_disk_code(game.game_code) : read_rom_codes(&game))) {
            return;     // A new one is looked at again at the next start, another one stays as it was
        }
        if (found.game >= 0 && game.check_code == before.check_code && memcmp(game.game_code, before.game_code, sizeof(game.game_code)) == 0) {
            *library_index_change_facts(found.game) = facts;
            maker.changed = true;
            return;
        }
        facts.flags = 0;
    }

    source_t source = find_source(found.path, game.game_code, game.check_code);
    bool ok = has_memory() && describe(&game, &facts, found.path, &source);
    if (maker.known_failed) {
        return;
    }
    if (ok && !(facts.flags & LIBRARY_KEEP_SUGGEST)) {
        if (copy_suggest(&game)) {
            facts.flags |= LIBRARY_KEEP_SUGGEST;
        } else {
            game.suggest = get_suggest(&source, get_version(&game, found.path).region < 3);
        }
    }
    if (ok && found.game >= 0) {
        library_index_set_title(found.game, game.title);
        *library_index_change(found.game) = game;
        *library_index_change_facts(found.game) = facts;
        maker.has_old_texts = true;
    } else if (ok) {
        game.path = library_index_add_text(found.path);
        game.best = library_index_all_count();
        memset(game.similar, 0xFF, sizeof(game.similar));
        ok = game.path != LIBRARY_NO_TEXT && library_index_add(&game, &facts) >= 0;
        maker.new_count += ok;
    }
    if (!ok && (found.game >= 0 || (maker.has_old_texts && library_index_is_full()))) {
        return;     // It keeps its texts, or comes at the next start. Nothing is left out.
    }
    if (!ok) {
        maker.is_full = library_index_is_full();
        maker.no_memory = !maker.is_full;
        return;
    }
    maker.changed = true;
    maker.unsaved++;
}

void library_maker_found (const char *path, const directory_t *directory) {
    if (maker.no_memory || strlen(path) >= sizeof(found.path)) {
        return;
    }
    int game = library_index_find_new(path);
    if (game < 0 && maker.is_full) {
        return;
    }
    bool same_file = false;
    if (game >= 0) {
        library_facts_t *facts = library_index_change_facts(game);
        bool same_size = facts->file_size == (uint32_t)directory->size;
        // The PC doesn't write the time, and older tools not even the size.
        bool is_unknown = facts->file_time == 0 && (facts->file_size == 0 || same_size);
        same_file = is_unknown || (same_size && facts->file_time == directory->time);
        if (is_unknown && directory->time != 0) {
            facts->file_size = directory->size;
            facts->file_time = directory->time;
            maker.changed = true;
        }
        // Texts from the PC stay. Those from an older games.idx don't.
        bool is_old = known.header.count > 0
            && ((facts->flags & LIBRARY_NO_FACTS) || (facts->games_stamp != 0 && facts->games_stamp != known.header.checksum));
        if (same_file && !is_old) {
            return;
        }
    }
    strcpy(found.path, path);
    found.game = game;
    found.same_file = same_file;
    found.directory = directory;
    found.sector = directory_first_sector(directory);
    found.size = directory->size;
    found.time = directory->time;
    maker.has_found = true;
    maker.work = known.header.count > 0 && !known.is_good ? WORK_READ_KNOWN : maker.prepared ? WORK_ADD : WORK_PREPARE;
}

/* The versions of each game */

static void free_versions (void) {
    free(versions.leader);
    free(versions.best);
    free(versions.of_group);
    free(versions.of_title);
    memset(&versions, 0, sizeof(versions));
}

static uint16_t *allocate_numbers (int count) {
    uint16_t *numbers = malloc(count * sizeof(*numbers));
    if (numbers) {
        memset(numbers, 0xFF, count * sizeof(*numbers));
    }
    return numbers;
}

static bool allocate_versions (void) {
    int count = library_index_all_count();
    versions.title_slots = 256;
    while (versions.title_slots < (uint32_t)count * 2) {
        versions.title_slots *= 2;
    }
    versions.leader = allocate_numbers(count + 1);
    versions.best = allocate_numbers(count + 1);
    versions.of_group = allocate_numbers(known.header.group_count);
    versions.of_title = allocate_numbers(versions.title_slots);
    return versions.leader && versions.best && versions.of_group && versions.of_title;
}

/** Without capitals, spaces and signs. Returns the length. */
static size_t get_plain_title (int game, char *out, size_t size) {
    size_t length = 0;
    for (const char *c = library_index_text(library_index_get(game)->title); *c && length < size; c++) {
        if ((uint8_t)*c >= 0x80 || isalnum((unsigned char)*c)) {
            out[length++] = (uint8_t)*c >= 0x80 ? *c : tolower((unsigned char)*c);
        }
    }
    return length;
}

/** The game with the same title that came first, which can be this one. */
static int find_title (int game) {
    char title[256], other[256];
    size_t length = get_plain_title(game, title, sizeof(title));
    if (length == 0) {
        return game;
    }
    uint32_t slot = fnv1a64_buf(title, length) & (versions.title_slots - 1);
    for (; versions.of_title[slot] != LIBRARY_NO_GAME; slot = (slot + 1) & (versions.title_slots - 1)) {
        int first = versions.of_title[slot];
        if (get_plain_title(first, other, sizeof(other)) == length && memcmp(title, other, length) == 0) {
            return first;
        }
    }
    versions.of_title[slot] = game;
    return game;
}

static int get_group (const source_t *source) {
    return source->has_game ? source->game.group : source->has_rom ? source->rom.group : -1;
}

static void group_known (int game) {
    source_t source = get_source(game);
    int group = get_group(&source);
    if (source.is_alone) {
        versions.leader[game] = game;
    } else if (group >= 0) {
        if (versions.of_group[group] == LIBRARY_NO_GAME) {
            versions.of_group[group] = game;
        }
        versions.leader[game] = versions.of_group[group];
        find_title(game);
    }
}

/** Files that games.idx doesn't know belong to a game with the same title. */
static void group_others (int game) {
    if (versions.leader[game] == LIBRARY_NO_GAME) {
        int first = find_title(game);
        versions.leader[game] = first == game ? game : versions.leader[first];
    }
}

/** The latest first */
static int compare_revisions (const char *a, const char *b) {
    size_t length = strlen(a) < strlen(b) ? strlen(a) : strlen(b);
    bool one_starts_other = length > 0 && strncmp(a, b, length) == 0;
    return one_starts_other ? strcmp(a, b) : strcmp(b, a);
}

static bool is_better (int left, int right) {
    version_t a = get_version_of(left), b = get_version_of(right);
    if (a.is_disk != b.is_disk) {
        return b.is_disk;
    }
    if (a.region != b.region) {
        return a.region < b.region;
    }
    if (a.is_beta != b.is_beta) {
        return b.is_beta;
    }
    int order = compare_revisions(a.revision, b.revision);
    return (order ? order : strcmp(library_index_text(library_index_get(left)->path), library_index_text(library_index_get(right)->path))) < 0;
}

static void find_best (int game) {
    uint16_t *best = &versions.best[versions.leader[game]];
    if (*best == LIBRARY_NO_GAME || is_better(game, *best)) {
        *best = game;
    }
}

static void set_best (int game) {
    library_game_t *info = library_index_change(game);
    info->best = versions.best[versions.leader[game]];
    source_t source = get_source(game);
    if (maker.known_failed) {
        return;
    }
    int group = get_group(&source);
    bool is_readable = get_version_of(info->best).region < 3;
    if (group >= 0 && !source.is_alone) {
        versions.of_group[group] = is_readable ? info->best : LIBRARY_NO_GAME;
    }
    if (!(library_index_change_facts(game)->flags & LIBRARY_KEEP_SUGGEST)) {
        info->suggest = get_suggest(&source, is_readable);
    }
}

static void set_similar (int game) {
    library_game_t *info = library_index_change(game);
    source_t source = get_source(game);
    int group = get_group(&source);
    uint16_t similar[KNOWN_SIMILAR];
    bool has_similar = group >= 0 && read_from_known((known.header.count * sizeof(known_t)) + (group * sizeof(similar)), similar, sizeof(similar));
    if (maker.known_failed) {
        return;
    }
    memset(info->similar, 0xFF, sizeof(info->similar));
    for (int i = 0, count = 0; has_similar && i < KNOWN_SIMILAR && count < LIBRARY_SIMILAR; i++) {
        int other = similar[i];
        if (other < known.header.group_count && versions.of_group[other] != LIBRARY_NO_GAME) {
            info->similar[count++] = versions.of_group[other];
        }
    }
}

/** Do the next few games that go into the file, in its order. Returns true at the end. */
static bool for_each_game (void (*step) (int game)) {
    int end = maker.next + STEP_GAMES;
    for (; maker.next < end && maker.next < library_index_all_count(); maker.next++) {
        int game = library_index_get_sorted(maker.next);
        if (saving.place[game] != LIBRARY_NO_GAME) {
            step(game);
        }
    }
    return maker.next >= library_index_all_count();
}

/* Writing the file */

static void free_saving (void) {
    free(saving.place);
    free(saving.text_place);
    free(saving.buffer);
    memset(&saving, 0, sizeof(saving));
}

/** What is gone now stays out, also if that changes before the end. */
static bool place_games (void) {
    int count = library_index_all_count();
    saving.place = allocate_numbers(count + 1);
    for (int i = 0; saving.place && i < count; i++) {
        int game = library_index_get_sorted(i);
        if (!library_check_is_gone(game)) {
            saving.place[game] = saving.count++;
        }
    }
    return saving.place;
}

/** The texts of a game in the order of the file. Returns NULL after the last. */
static uint32_t *get_text (library_game_t *game, library_facts_t *facts, int index) {
    uint32_t *texts[] = {
        &game->path, &game->title, &game->hook, &game->genres, &game->developer, &facts->genres, &facts->publisher, &facts->series,
    };
    return index < (int)(sizeof(texts) / sizeof(texts[0])) ? texts[index] : NULL;
}

static void place_texts (int game) {
    uint32_t *text;
    for (int i = 0; (text = get_text(library_index_change(game), library_index_change_facts(game), i)); i++) {
        size_t size = strlen(library_index_text(*text)) + 1;
        uint32_t *place = size > 1 && size <= TEXT_SIZE_MAX ? &saving.text_place[library_index_find_text(*text)] : NULL;
        if (place && *place == 0) {
            *place = saving.text_size;
            saving.text_size += size;
        }
    }
}

static uint32_t get_new_offset (uint32_t offset) {
    return library_index_text(offset)[0] ? saving.text_place[library_index_find_text(offset)] : 0;
}

static void add_to_buffer (const void *data, size_t size) {
    memcpy(&saving.buffer[saving.used], data, size);
    saving.used += size;
}

static void add_game (int game) {
    library_game_t info = *library_index_get(game);
    library_facts_t facts = *library_index_change_facts(game);
    uint32_t *text;
    for (int i = 0; (text = get_text(&info, &facts, i)); i++) {
        *text = get_new_offset(*text);
    }
    if (saving.part == 1) {
        if (facts.flags & LIBRARY_NO_FACTS) {
            facts.flags &= ~LIBRARY_NO_FACTS;
            facts.games_stamp = NO_GAMES_STAMP;
        }
        add_to_buffer(&facts, sizeof(facts));
        return;
    }
    // A version or a similar game can be gone.
    uint16_t best = saving.place[info.best];
    info.best = best != LIBRARY_NO_GAME ? best : saving.place[game];
    uint16_t similar[LIBRARY_SIMILAR];
    memset(similar, 0xFF, sizeof(similar));
    for (int i = 0, count = 0; i < LIBRARY_SIMILAR; i++) {
        uint16_t place = info.similar[i] != LIBRARY_NO_GAME ? saving.place[info.similar[i]] : LIBRARY_NO_GAME;
        if (place != LIBRARY_NO_GAME) {
            similar[count++] = place;
        }
    }
    memcpy(info.similar, similar, sizeof(similar));
    add_to_buffer(&info, sizeof(info));
}

/** Fill the buffer. Returns false when there is nothing left. */
static bool fill_buffer (void) {
    int end = library_index_all_count();
    for (; saving.part < 2; saving.part++, maker.next = 0) {
        for (; maker.next < end; maker.next++) {
            int game = library_index_get_sorted(maker.next);
            if (saving.place[game] == LIBRARY_NO_GAME) {
                continue;
            }
            if (saving.used + sizeof(library_game_t) > WRITE_SIZE) {
                return true;
            }
            add_game(game);
        }
    }
    if (saving.text_position == 0) {
        if (saving.used == WRITE_SIZE) {
            return true;
        }
        add_to_buffer("", 1);
        saving.text_position = 1;
    }
    for (; maker.next < end; maker.next++, saving.text = 0) {
        int game = library_index_get_sorted(maker.next);
        uint32_t *text;
        for (; saving.place[game] != LIBRARY_NO_GAME
            && (text = get_text(library_index_change(game), library_index_change_facts(game), saving.text)); saving.text++) {
            if (get_new_offset(*text) != saving.text_position) {
                continue;       // It is there already
            }
            const char *string = library_index_text(*text);
            size_t size = strlen(string) + 1;
            if (saving.used + size > WRITE_SIZE) {
                return true;
            }
            add_to_buffer(string, size);
            saving.text_position += size;
        }
    }
    // At least one more zero, and whole words
    do {
        if (saving.used == WRITE_SIZE) {
            return true;
        }
        add_to_buffer("", 1);
        saving.text_position++;
    } while (saving.text_position % sizeof(uint32_t) != 0);
    return false;
}

/** Writes whole sectors. What is left goes to the start of the next buffer. Returns whether it worked. */
static bool write_buffer (bool is_last) {
    size_t size = is_last ? saving.used : saving.used / SECTOR_SIZE * SECTOR_SIZE;
    size_t skipped = saving.has_header ? 0 : sizeof(library_header_t);
    saving.has_header = true;
    saving.checksum = library_index_add_checksum(saving.checksum, (const uint32_t *)&saving.buffer[skipped], (size - skipped) / sizeof(uint32_t));
    bool ok = fwrite(saving.buffer, 1, size, maker.file) == size;
    saving.used -= size;
    memmove(saving.buffer, &saving.buffer[size], saving.used);
    return ok;
}

/** The real header comes last, so nothing takes half of the file for a list. */
static bool open_new_file (void) {
    // With the zeros at the end
    maker.is_too_long = !library_index_fits(saving.count, (saving.text_size + sizeof(uint32_t)) & ~(sizeof(uint32_t) - 1));
    if (maker.is_too_long) {
        return false;       // The next start couldn't load it
    }
    maker.file = safe_file_open(maker.path);
    if (maker.file) {
        setbuf(maker.file, NULL);
        memset(saving.buffer, 0, sizeof(library_header_t));
        saving.used = sizeof(library_header_t);
        saving.checksum = FNV1A_32_OFFSET_BASIS;
    }
    return maker.file;
}

/** Also after an error. The next start tries again. */
static void end_saving (void) {
    if (maker.file) {
        safe_file_discard(maker.file, maker.path);
        maker.file = NULL;
    }
    free_versions();
    free_saving();
    library_index_end_adding();
    maker.prepared = false;
    maker.changed = false;
    maker.unsaved = 0;
    maker.work = WORK_NONE;
}

static library_header_t get_header (void) {
    return (library_header_t) {
        .magic = LIBRARY_MAGIC, .facts_size = sizeof(library_facts_t), .count = saving.count,
        .text_size = saving.text_position, .checksum = saving.checksum,
    };
}

static bool write_header (void) {
    library_header_t header = get_header();
    maker.position = 0;
    return fseek(maker.file, 0, SEEK_SET) == 0 && fwrite(&header, sizeof(header), 1, maker.file) == 1;
}

/** The next part of what is on the card now. Returns whether it is right. */
static bool read_back (bool *more) {
    library_header_t header = get_header();
    size_t size = sizeof(header) + (saving.count * (sizeof(library_game_t) + sizeof(library_facts_t))) + saving.text_position;
    size_t part = size - maker.position < WRITE_SIZE ? size - maker.position : WRITE_SIZE;
    if (fseek(maker.file, maker.position, SEEK_SET) != 0 || fread(saving.buffer, 1, part, maker.file) != part) {
        return false;
    }
    size_t skipped = 0;
    if (maker.position == 0) {
        skipped = sizeof(header);
        saving.read_checksum = FNV1A_32_OFFSET_BASIS;
        if (memcmp(saving.buffer, &header, sizeof(header)) != 0) {
            return false;
        }
    }
    saving.read_checksum = library_index_add_checksum(saving.read_checksum, (const uint32_t *)&saving.buffer[skipped], (part - skipped) / sizeof(uint32_t));
    maker.position += part;
    *more = maker.position < size;
    return *more || saving.read_checksum == saving.checksum;
}

/* The steps */

static void go_on_with (work_t work) {
    maker.work = work;
    maker.next = 0;
}

/** Something is new. Without games.idx, the versions and similar games stay as they are. */
static void start_versions (void) {
    if (known.header.count > 0 && !known.is_good) {
        maker.work = WORK_READ_KNOWN;
        return;
    }
    maker.unsaved = 0;
    if (!place_games() || (known.is_good && !allocate_versions())) {
        maker.no_memory = true;
        end_saving();
        return;
    }
    go_on_with(known.is_good ? WORK_GROUP_KNOWN : WORK_PREPARE_SAVE);
}

static void prepare (void) {
    bool failed = false;
    bool is_ready = maker.prepared || library_index_prepare_adding(&failed);
    if (is_ready && maker.work == WORK_PREPARE_SAVE) {
        saving.buffer = malloc(WRITE_SIZE);
        saving.text_size = 1;
        saving.text_place = calloc(library_index_text_slots(), sizeof(*saving.text_place));
        failed = !saving.buffer || !saving.text_place;
    }
    if (failed) {
        maker.no_memory = true;
        end_saving();
    } else if (is_ready) {
        maker.prepared = true;
        go_on_with(maker.work + 1);
    }
}

library_maker_state_t library_maker_step (void) {
    if (maker.known_failed && known.file) {
        forget_known();
        end_saving();
    }
    if (maker.work >= WORK_OPEN_FILE && !sound_allows_card_work(&maker.waited)) {
        return LIBRARY_MAKER_NEXT_FRAME;
    }
    switch (maker.work) {
        case WORK_NONE: {
            bool is_enough = maker.finishing || maker.unsaved >= SAVE_EVERY + library_index_all_count() - maker.unsaved;
            // After a read error the menu knows too little to write anything. Without memory, the list on the card is the better one.
            if (!maker.changed || !is_enough || maker.known_failed || sector_cache_get_failures() != maker.failures || (maker.no_memory && library_index_has_file())) {
                return LIBRARY_MAKER_IDLE;
            }
            start_versions();
            return LIBRARY_MAKER_GOES_ON;
        }

        case WORK_LOOK_FOR_KNOWN:
            open_known();
            if (known.file) {
                fclose(known.file);
                known.file = NULL;
            }
            for (int i = 0; i < library_index_count() && !maker.keeps_suggest; i++) {
                maker.keeps_suggest = library_index_change_facts(i)->flags & LIBRARY_KEEP_SUGGEST;
            }
            maker.work = WORK_NONE;
            return LIBRARY_MAKER_NEXT_FRAME;

        case WORK_READ_KNOWN:
            if (!read_known()) {
                maker.work = maker.no_memory || !maker.has_found ? WORK_NONE : WORK_PREPARE;
            }
            return LIBRARY_MAKER_NEXT_FRAME;

        case WORK_PREPARE:
        case WORK_PREPARE_SAVE:
            prepare();
            return LIBRARY_MAKER_GOES_ON;

        case WORK_ADD:
            maker.work = WORK_NONE;
            maker.has_found = false;
            add_found();
            return LIBRARY_MAKER_GOES_ON;

        case WORK_GROUP_KNOWN:
        case WORK_GROUP_OTHERS:
        case WORK_FIND_BEST:
        case WORK_SET_BEST:
        case WORK_SET_SIMILAR: {
            static void (*const steps[]) (int game) = { group_known, group_others, find_best, set_best, set_similar };
            if (for_each_game(steps[maker.work - WORK_GROUP_KNOWN])) {
                // From now on, games name others by their number, so the menu has to know all of them.
                if (maker.work == WORK_FIND_BEST || maker.work == WORK_SET_SIMILAR) {
                    library_index_publish();
                }
                go_on_with(maker.work + 1);
            }
            return LIBRARY_MAKER_GOES_ON;
        }

        case WORK_PLACE_TEXTS:
            free_versions();
            if (for_each_game(place_texts)) {
                go_on_with(WORK_OPEN_FILE);
            }
            return LIBRARY_MAKER_GOES_ON;

        case WORK_OPEN_FILE:
            if (card_space_is_looking()) {
                return LIBRARY_MAKER_NEXT_FRAME;
            }
            sector_cache_leave_stream(false);   // This reads for the music, too
            maker.work = WORK_WRITE;
            if (!open_new_file()) {
                end_saving();
            }
            return LIBRARY_MAKER_NEXT_FRAME;

        case WORK_WRITE: {
            bool more = fill_buffer();
            if (!write_buffer(!more)) {
                end_saving();
            } else if (!more) {
                maker.work = WORK_WRITE_HEADER;
            }
            return LIBRARY_MAKER_NEXT_FRAME;
        }

        case WORK_WRITE_HEADER:
            maker.work = WORK_READ_BACK;
            if (!write_header()) {
                end_saving();
            }
            return LIBRARY_MAKER_NEXT_FRAME;

        case WORK_READ_BACK: {
            bool more = false;
            if (!read_back(&more)) {
                end_saving();
            } else if (!more) {
                maker.work = WORK_CLOSE_FILE;
            }
            return LIBRARY_MAKER_NEXT_FRAME;
        }

        case WORK_CLOSE_FILE: {
            sector_cache_leave_stream(false);
            bool closed = safe_file_close(maker.file, maker.path);
            maker.file = NULL;
            maker.work = WORK_REPLACE_FILE;
            if (!closed) {
                end_saving();
            }
            return LIBRARY_MAKER_NEXT_FRAME;
        }

        case WORK_REPLACE_FILE:
            sector_cache_leave_stream(false);
            safe_file_replace(maker.path);
            end_saving();
            return LIBRARY_MAKER_NEXT_FRAME;
    }
    return LIBRARY_MAKER_IDLE;
}

void library_maker_start (const char *storage_prefix) {
    library_maker_stop();
    maker.prefix_length = strlen(storage_prefix);
    snprintf(maker.path, sizeof(maker.path), "%s%s", storage_prefix, LIBRARY_FILE);
    snprintf(maker.known_path, sizeof(maker.known_path), "%s%s", storage_prefix, LIBRARY_GAMES_FILE);
    maker.failures = sector_cache_get_failures();
    maker.work = WORK_LOOK_FOR_KNOWN;
}

void library_maker_leave_out_missing (void) {
    maker.changed = true;
}

void library_maker_finish (void) {
    maker.finishing = true;
}

void library_maker_stop (void) {
    // The games stay in the library, so they still have to get into the file.
    bool changed = maker.changed;
    int new_count = maker.new_count;
    bool has_old_texts = maker.has_old_texts, is_too_long = maker.is_too_long;
    end_saving();
    forget_known();
    memset(&maker, 0, sizeof(maker));
    maker.has_old_texts = has_old_texts;
    maker.is_too_long = is_too_long;
    if (changed) {
        maker.changed = true;
        maker.new_count = maker.unsaved = new_count;
    }
}

int library_maker_get_new_count (void) {
    return maker.new_count;
}

bool library_maker_has_left_out (void) {
    return maker.no_memory || maker.is_full || maker.is_too_long;
}
