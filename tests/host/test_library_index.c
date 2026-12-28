#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

static unsigned long long fake_time;
#include "flaky_file.h"

#define get_ticks_us() (fake_time += 100)

static bool has_expansion_pak = true;
static size_t memory = 1 << 30;
bool is_memory_expanded (void) { return has_expansion_pak; }
bool memory_is_free (size_t bytes) { return true; }
size_t memory_left (void) { return memory; }
void sector_cache_leave_stream (bool leave) {}

#include "menu/path.c"
#include "game_name.c"
#include "library_index.c"
#include "library_check.c"
#include "card_walk.c"
#include "game_type.c"
#include "utils/fs.c"
#include "utils/safe_file.c"
#include "discover_shelves.c"

#define FILE_NAME   "menu/library.idx"
#define COUNT       12
#define NOW         1800000000
#define DAY         (24 * 60 * 60)

enum { KART_USA, KART_EU, RACER, SHOOTER, SHOOTER_2, PUZZLE, ZELDA, HACK, UNKNOWN, DISK, DISK_2, DISK_CODE };

static const char *PATHS[COUNT] = {
    "USA/Kart (USA).z64", "EU/Kart (Europe).n64", "USA/Racer.z64", "USA/Shooter.z64", "USA/Shooter 2.z64",
    "USA/Puzzle.z64", "USA/Zelda.z64", "Hacks/Kart Hack.z64", "file.z64", "Disk.ndd",
    "Disk 2.ndd", "NUD-EFZE-USA.ndd",
};

// test_make_list.py tests how the list gets new games.
void library_maker_start (const char *storage_prefix) {}
void library_maker_found (const char *path, const directory_t *directory) {}
library_maker_state_t library_maker_step (void) { return LIBRARY_MAKER_IDLE; }
void library_maker_finish (void) {}
void library_maker_leave_out_missing (void) {}
void library_maker_stop (void) {}
int library_maker_get_new_count (void) { return 0; }
bool library_maker_has_left_out (void) { return false; }

// The index is sorted by key, so tests translate between the names above and positions.
static int position[COUNT];
static struct {
    header_t header;
    library_game_t games[COUNT];
    library_facts_t facts[COUNT];
    char texts[512];
} file;

static int compare_keys (const void *a, const void *b) {
    uint64_t x = path_make_key(PATHS[*(const int *)a]), y = path_make_key(PATHS[*(const int *)b]);
    return (x > y) - (x < y);
}

static uint32_t add_text (const char *text) {
    uint32_t offset = file.header.text_size;
    strcpy(&file.texts[offset], text);
    file.header.text_size += strlen(text) + 1;
    return offset;
}

static void set_game (int name, uint32_t developer, uint32_t genres, int players, int suggest) {
    library_game_t *game = &file.games[position[name]];
    *game = (library_game_t) {
        .key = path_make_key(PATHS[name]), .check_code = 0x100 + name, .path = add_text(PATHS[name]),
        .developer = developer, .genres = genres, .players_min = players ? 1 : 0, .players_max = players,
        .suggest = suggest, .best = position[name], .is_disk = name >= DISK,
    };
    memset(game->similar, 0xFF, sizeof(game->similar));
}

/** Numbers are in the byte order of the PC. */
static void make_index (void) {
    int order[COUNT];
    for (int i = 0; i < COUNT; i++) {
        order[i] = i;
    }
    qsort(order, COUNT, sizeof(*order), compare_keys);
    for (int i = 0; i < COUNT; i++) {
        position[order[i]] = i;
    }
    file.header = (header_t) { .magic = LIBRARY_MAGIC, .facts_size = sizeof(library_facts_t), .count = COUNT, .text_size = 1 };
    uint32_t nintendo = add_text("Nintendo"), rare = add_text("Rare");
    uint32_t racing = add_text("Racing"), action = add_text("Action");
    set_game(KART_USA, nintendo, racing, 4, 100);
    set_game(KART_EU, nintendo, racing, 4, 100);
    file.games[position[KART_EU]].best = position[KART_USA];
    set_game(RACER, rare, racing, 2, 50);
    set_game(SHOOTER, rare, action, 4, 10);
    set_game(SHOOTER_2, rare, action, 4, 60);
    set_game(PUZZLE, nintendo, add_text("Puzzle"), 4, 1);
    set_game(ZELDA, nintendo, add_text("Adventure"), 1, 200);
    set_game(HACK, 0, racing, 4, 0);
    set_game(UNKNOWN, 0, 0, 0, 0);
    set_game(DISK, 0, 0, 1, 1);
    set_game(DISK_2, 0, 0, 0, 0);
    set_game(DISK_CODE, 0, 0, 0, 0);
    file.games[position[DISK_2]].title = add_text("Expansion Kit");
    file.games[position[DISK_CODE]].title = add_text("NUD-EFZE-USA");
    memcpy(file.games[position[DISK_2]].game_code, "EFZE", 4);
    memcpy(file.games[position[DISK_CODE]].game_code, "EFZE", 4);
    file.games[position[KART_USA]].similar[0] = position[RACER];
    file.games[position[KART_USA]].similar[1] = position[SHOOTER];
    file.header.text_size = (file.header.text_size + 4) & ~3;
}

static void write_index (size_t size) {
    size_t words = (sizeof(file.games) + sizeof(file.facts) + file.header.text_size) / 4;
    file.header.checksum = library_index_add_checksum(FNV1A_32_OFFSET_BASIS, (const uint32_t *)file.games, words);
    FILE *f = fopen(FILE_NAME, "wb");
    size_t full = sizeof(header_t) + words * 4;
    assert(f && fwrite(&file, 1, size && size < full ? size : full, f) > 0 && fclose(f) == 0);
}

static bool loads (void) {
    library_index_load("");
    return library_index_count() > 0;
}

static void test_file (void) {
    assert(!loads()); // No file
    write_index(0);
    assert(loads() && library_index_count() == COUNT);
    for (int i = 0; i < COUNT; i++) {
        assert(library_index_find(PATHS[i], 0) == position[i]);
        assert(strcmp(library_index_text(library_index_get(position[i])->path), PATHS[i]) == 0);
    }
    assert(library_index_find("sd:/usa/KART (usa).Z64", 0) == position[KART_USA]);
    assert(library_index_find("sd:/moved.z64", 0x100 + ZELDA) == position[ZELDA]);
    assert(library_index_find("sd:/other.z64", 0) == -1 && library_index_find("", 5) == -1);
    assert(strcmp(library_index_text(library_index_get(position[DISK_CODE])->title), "Expansion Kit") == 0);
}

/** The best suggestion is the last. Games with the same title count once. */
static void test_folder (void) {
    write_index(0);
    assert(loads());
    for (int i = KART_USA; i <= ZELDA; i++) {
        library_index_change(position[i])->title = library_index_get(position[i])->path;
    }
    library_index_change(position[SHOOTER])->title = library_index_change(position[SHOOTER_2])->title;
    uint16_t found[8];
    assert(library_index_find_in_folder("sd:/usa", found, 8) == 5);
    assert(found[4] == position[ZELDA] && found[3] == position[KART_USA] && found[2] == position[SHOOTER_2]
        && found[1] == position[RACER] && found[0] == position[PUZZLE]);
    assert(library_index_find_in_folder("/USA", found, 2) == 2 && found[1] == position[ZELDA] && found[0] == position[KART_USA]);
    assert(library_index_find_in_folder("sd:/US", found, 8) == 0);

    library_folders_t folders = library_index_find_folders("sd:/");
    assert(library_folders_have(&folders, "usa") && !library_folders_have(&folders, "US") && !library_folders_have(&folders, ""));
    free(folders.names);
    folders = library_index_find_folders("sd:/USA");
    assert(!library_folders_have(&folders, "USA"));
    free(folders.names);
}

/** The same path as the page of a game writes to the playtime. */
static void test_paths (void) {
    write_index(0);
    assert(loads());
    for (int i = 0; i < COUNT; i++) {
        char path[64];
        library_index_get_path(position[i], "sd:/", path, sizeof(path));
        path_t *expected = path_init("sd:/", "/");
        path_push(expected, (char *)PATHS[i]);
        assert(strcmp(path, path_get(expected)) == 0);
        path_free(expected);
    }
}

static void test_damaged_files (void) {
    size_t full = sizeof(header_t) + sizeof(file.games) + sizeof(file.facts) + file.header.text_size;
    for (size_t size = 1; size < full; size += 7) {
        write_index(size);
        assert(!loads());
    }
    // Every byte matters.
    for (size_t i = 0; i < full; i++) {
        write_index(0);
        FILE *f = fopen(FILE_NAME, "r+b");
        assert(f && fseek(f, i, SEEK_SET) == 0);
        int value = fgetc(f);
        assert(fseek(f, i, SEEK_SET) == 0 && fputc(value ^ 0x80, f) != EOF && fclose(f) == 0);
        assert(!loads());
    }
    // Wrong references with a good checksum.
    library_game_t *game = &file.games[3], saved = *game;
#define REJECTS(change) game->change; write_index(0); assert(!loads()); *game = saved
    REJECTS(best = COUNT);
    REJECTS(similar[7] = COUNT);
    REJECTS(title = file.header.text_size);
    REJECTS(path = 0xFFFFFFFF);
    REJECTS(developer = file.header.text_size + 1);
    header_t header = file.header;
    file.header.text_size -= 4; // Last text without an end
    file.texts[file.header.text_size - 1] = 'x';
    write_index(0);
    assert(!loads());
    file.header = header;
    make_index();
    assert(library_index_find("a", 1) == -1);
}

static bool shelf_is (shelf_t shelf, int count, const int *names) {
    bool same = shelf.count == count;
    for (int i = 0; same && i < count; i++) {
        same = shelf.games[i] == position[names[i]];
    }
    return same;
}
#define SHELF_IS(shelf, ...) shelf_is(shelf, sizeof((int[]) { __VA_ARGS__ }) / sizeof(int), (int[]) { __VA_ARGS__ })

static bool contains (shelf_t shelf, int name) {
    return shelf_contains(&shelf, position[name]);
}

static void test_tell_apart (void) {
    char note[GAME_VERSION_LENGTH] = "";
    for (int i = 0; i < COUNT; i++) {
        file.games[i].title = file.games[i].path;
    }
    write_index(0);
    assert(loads());
    library_index_tell_apart(position[RACER], false, note, sizeof(note));
    library_index_tell_apart(-1, false, note, sizeof(note));
    assert(note[0] == '\0');

    // The hack has the title and the version of the American one.
    file.games[position[HACK]].title = file.games[position[KART_USA]].title = file.games[position[KART_EU]].title;
    // The same file twice in a folder
    file.games[position[SHOOTER_2]].title = file.games[position[SHOOTER]].title = add_text("Shoot");
    file.header.text_size = (file.header.text_size + 4) & ~3;
    write_index(0);
    assert(loads());
    library_index_tell_apart(position[HACK], false, note, sizeof(note));
    assert(strcmp(note, "Hacks") == 0);
    library_index_tell_apart(position[HACK], false, note, 9);
    assert(strcmp(note, "Hacks, H") == 0);
    strcpy(note, "Europe");
    library_index_tell_apart(position[KART_EU], false, note, sizeof(note));
    assert(strcmp(note, "Europe") == 0);
    note[0] = '\0';
    library_index_tell_apart(position[KART_USA], true, note, sizeof(note));
    assert(note[0] == '\0');
    library_index_tell_apart(position[SHOOTER], true, note, sizeof(note));
    assert(strcmp(note, ".z64") == 0);
    make_index();
}

static void add_file (const char *path) {
    char full[128];
    snprintf(full, sizeof(full), "card/%s", path);
    FILE *f = fopen(full, "wb");
    assert(f && fclose(f) == 0);
}

/** The Kart in the USA folder and the whole EU folder are gone. */
/** Whatever can't be read when the menu starts is read later. */
static void test_read_errors (void) {
    write_index(0);
    fail_every = 2;
    assert(loads());
    fail_every = 1;
    assert(!loads() && library_index_is_loading());
    for (int i = 0; i < 100; i++) {
        assert(library_check_poll(false) && library_index_is_loading());
    }
    fail_every = 2;
    for (int i = 0; library_index_is_loading(); i++) {
        assert(i < 10);
        fake_time += RETRY_MAX_US;
        library_check_poll(false);
    }
    assert(library_index_count() == COUNT);

    // A file that is damaged, too short or missing stays that way.
    fail_every = 0;
    write_index(sizeof(header_t) + 100);
    assert(!loads() && !library_index_is_loading());
    write_index(5);
    assert(!loads() && !library_index_is_loading());
    unlink(FILE_NAME);
    assert(!loads() && !library_index_is_loading());
}

static void test_check (void) {
    write_index(0);
    assert(loads());
    assert(mkdir("card", 0700) == 0 && mkdir("card/USA", 0700) == 0 && mkdir("card/Hacks", 0700) == 0);
    add_file("USA/RACER.z64");  // The case does not matter
    add_file("USA/Shooter.z64");
    add_file("USA/Shooter 2.z64");
    add_file("USA/Puzzle.z64");
    add_file("USA/Zelda.z64");
    add_file("Hacks/Kart Hack.z64");
    add_file("Disk.ndd");
    add_file("Disk 2.ndd");
    add_file("NUD-EFZE-USA.ndd");
    assert(!library_check_is_missing(position[KART_USA]));
    int calls = 0;
    while (!library_check_poll(false)) {
        assert(++calls < 100);
    }
    for (int i = 0; i < COUNT; i++) {
        assert(library_check_is_missing(position[i]) == (i == KART_USA || i == KART_EU || i == UNKNOWN));
    }
    assert(library_check_missing_count() == 3);
    library_check_set_missing("sd:/USA/Zelda.z64");
    library_check_set_missing("sd:/USA/Zelda.z64");
    library_check_set_missing("sd:/something else");
    library_check_set_there("sd:/USA/Zelda.z64");
    assert(!library_check_is_missing(position[ZELDA]) && library_check_missing_count() == 3);
    library_check_set_missing("sd:/USA/Zelda.z64");
    assert(library_check_is_missing(position[ZELDA]) && library_check_missing_count() == 4);

    played_list_t *played = calloc(1, sizeof(*played) + COUNT * sizeof(played->games[0]));
    played->count = COUNT;
    played->games[position[KART_USA]] = (played_t) { .last_played = 5, .seconds = 9999, .last_version = position[KART_EU] };
    played->games[position[RACER]] = (played_t) { .last_played = 3, .seconds = 9999, .last_version = position[RACER] };
    for (int players = 1; players <= 5; players++) {
        assert(discover_has_suggestion(players) == (discover_tonight(players, 1, NULL, 0).count > 0));
    }
    assert(discover_has_suggestion(0));
    assert(SHELF_IS(discover_continue(played), RACER));
    assert(SHELF_IS(discover_forgotten(played, NOW, NULL), RACER));
    for (uint32_t seed = 0; seed < 200; seed++) {
        assert(!contains(discover_tonight(1, seed, NULL, 0), ZELDA));
        assert(!contains(discover_not_played(played, seed, NULL, 0), ZELDA));
    }
    free(played);

    shelf_t shelf = { .count = 3, .games = { position[ZELDA], position[RACER], position[KART_USA] } };
    shelf_t others = { .count = 2, .games = { position[RACER], position[PUZZLE] } };
    assert(discover_replace_missing(&shelf, &others) && SHELF_IS(shelf, PUZZLE, RACER));
    assert(!discover_replace_missing(&shelf, &others) && SHELF_IS(shelf, PUZZLE, RACER));
    assert(system("rm -r card") == 0);
}

static void test_shelves (void) {
    write_index(0);
    assert(loads());
    playtime_entry_t entries[] = {
        { .path = "sd:/EU/Kart (Europe).n64", .total_seconds = 400, .last_played = NOW - 100 * DAY },
        { .path = "sd:/USA/Kart (USA).z64", .total_seconds = 400, .last_played = NOW - 200 * DAY },
        { .path = "sd:/USA/Racer.z64", .total_seconds = 60, .last_played = NOW - 2 * DAY },
        { .path = "sd:/old folder/Zelda.z64", .game_id = "NZLE-00-0000000000000106", .total_seconds = 90000, .last_played = NOW - 90 * DAY },
        { .path = "sd:/USA/Shooter.z64", .total_seconds = 100, .last_played = NOW - 3 * DAY },
        { .path = "sd:/gone.z64", .total_seconds = 5000, .last_played = NOW },
        { .path = NULL },
    };
    playtime_db_t playtime = { .entries = entries, .count = sizeof(entries) / sizeof(*entries) };
    bookkeeping_t bookkeeping = {0};
    bookkeeping.favorite_items[5] = (bookkeeping_item_t) { .bookkeeping_type = BOOKKEEPING_TYPE_ROM, .primary_path = path_create("sd:/USA/Puzzle.z64") };
    played_list_t *played = discover_get_played(&playtime, &bookkeeping);
    assert(played);

    // The versions of a game count together, and the one played last is shown.
    assert(played->games[position[KART_USA]].seconds == 800 && played->games[position[KART_EU]].seconds == 0);
    // Shooter was only tried. So was Racer, but it was the last one.
    shelf_t recent = discover_continue(played);
    assert(SHELF_IS(recent, RACER, ZELDA, KART_EU));

    // Favorites first, also without playtime.
    assert(SHELF_IS(discover_forgotten(played, NOW, NULL), PUZZLE, ZELDA));
    assert(SHELF_IS(discover_forgotten(played, NOW, &recent), PUZZLE));
    // The clock was reset.
    assert(!contains(discover_forgotten(played, 1000, NULL), ZELDA));

    bool seen[COUNT] = {0};
    for (uint32_t seed = 0; seed < 2000; seed++) {
        shelf_t shelf = discover_not_played(played, seed, NULL, 0);
        assert(shelf.count == 5 && !contains(shelf, ZELDA) && !contains(shelf, KART_USA) && !contains(shelf, HACK) && !contains(shelf, UNKNOWN));

        shelf = discover_tonight(1, seed, NULL, 0);
        assert(shelf.count == 4);
        for (int i = 0; i < shelf.count; i++) {
            for (int j = 0; j < i; j++) {
                assert(library_index_get(shelf.games[i])->genres != library_index_get(shelf.games[j])->genres);
            }
        }
        shelf = discover_tonight(4, seed, NULL, 0);
        assert(shelf.count == 3 && !contains(shelf, ZELDA) && !contains(shelf, RACER) && contains(shelf, KART_USA) && contains(shelf, PUZZLE));
        assert(!contains(discover_tonight(4, seed, (const shelf_t *[]) { NULL, &recent }, 2), KART_USA));
        shelf_t again = discover_tonight(4, seed, NULL, 0);
        assert(memcmp(&shelf, &again, sizeof(shelf)) == 0);
        for (int name = 0; name < COUNT; name++) {
            seen[name] |= contains(shelf, name);
        }
    }
    assert(seen[SHOOTER] && seen[SHOOTER_2]);

    shelf_t similar = discover_similar(position[KART_USA]);
    assert(SHELF_IS(similar, RACER, SHOOTER));
    assert(SHELF_IS(discover_same_developer(position[SHOOTER], NULL), SHOOTER_2, RACER));
    assert(SHELF_IS(discover_same_developer(position[SHOOTER], &similar), SHOOTER_2));
    assert(SHELF_IS(discover_same_developer(position[KART_EU], NULL), ZELDA, PUZZLE));
    assert(discover_same_developer(position[UNKNOWN], NULL).count == 0 && discover_similar(position[UNKNOWN]).count == 0);

    // Nothing played
    free(played);
    playtime.count = 0;
    played = discover_get_played(&playtime, &(bookkeeping_t) {0});
    assert(discover_continue(played).count == 0 && discover_forgotten(played, NOW, NULL).count == 0);
    free(played);
    path_free(bookkeeping.favorite_items[5].primary_path);
}

static void write_index_with_facts (size_t facts_size) {
    header_t header = file.header;
    header.facts_size = facts_size;
    size_t size = (sizeof(file.games) + COUNT * facts_size) + header.text_size;
    uint8_t *body = malloc(size);
    memset(body, 0xAB, size);
    memcpy(body, file.games, sizeof(file.games));
    for (int i = 0; i < COUNT; i++) {
        size_t known = facts_size < sizeof(library_facts_t) ? facts_size : sizeof(library_facts_t);
        memcpy(&body[sizeof(file.games) + i * facts_size], &file.facts[i], known);
    }
    memcpy(&body[(sizeof(file.games) + COUNT * facts_size)], file.texts, header.text_size);
    header.checksum = library_index_add_checksum(FNV1A_32_OFFSET_BASIS, (const uint32_t *)body, size / 4);
    FILE *f = fopen(FILE_NAME, "wb");
    assert(f && fwrite(&header, sizeof(header), 1, f) == 1 && fwrite(body, size, 1, f) == 1 && fclose(f) == 0);
    free(body);
}

static void test_facts (void) {
    file.facts[position[RACER]] = (library_facts_t) { .genres = file.games[position[RACER]].genres, .series = file.games[position[ZELDA]].path, .month = 12, .day = 31, .flags = LIBRARY_DEVELOPER_UNKNOWN };
    write_index(0);
    assert(loads());
    const library_facts_t *entry = library_index_get_facts(position[RACER]);
    assert(strcmp(library_index_text(entry->genres), "Racing") == 0 && strcmp(library_index_text(entry->series), PATHS[ZELDA]) == 0);
    assert(entry->month == 12 && entry->day == 31 && entry->flags == LIBRARY_DEVELOPER_UNKNOWN);
    file.facts[position[RACER]].publisher = file.header.text_size;
    write_index(0);
    assert(!loads());
    file.facts[position[RACER]].publisher = 0;
    file.facts[position[RACER]].month = 13;
    write_index(0);
    assert(!loads());
    file.facts[position[RACER]].month = 0;

    // The file of an older tool has no facts. A newer one can have more than this menu knows.
    write_index_with_facts(0);
    assert(loads() && !library_index_get_facts(0));
    assert(strcmp(library_index_text(library_index_get(position[ZELDA])->path), PATHS[ZELDA]) == 0);
    write_index_with_facts(24);
    assert(loads() && library_index_get_facts(position[RACER])->day == 31);
    assert(strcmp(library_index_text(library_index_get_facts(position[RACER])->genres), "Racing") == 0);
    assert(strcmp(library_index_text(library_index_get(position[ZELDA])->path), PATHS[ZELDA]) == 0);
    write_index_with_facts(12);
    assert(!loads());
    write_index_with_facts(18);
    assert(!loads());
}

/** After test_check(), so that it is known which games are there. */
static void test_find_code (void) {
    memcpy(file.games[position[KART_USA]].game_code, "NKTE", 4);
    memcpy(file.games[position[KART_EU]].game_code, "NKTP", 4);
    memcpy(file.games[position[HACK]].game_code, "NKTE", 4);
    memcpy(file.games[position[RACER]].game_code, "NRCE", 4);
    file.games[position[KART_USA]].hook = file.games[position[KART_EU]].hook = 1;
    write_index(0);
    assert(loads());
    library_check_set_there(PATHS[RACER]);
    library_check_set_there(PATHS[KART_USA]);
    library_check_set_there(PATHS[KART_EU]);
    library_check_set_there(PATHS[HACK]);
    assert(library_index_find_code("NKTE") == position[KART_USA] && library_index_find_code("nktj") == position[KART_USA]);
    // Another code for the same game, and a name after the code
    assert(library_index_find_code("NXXE,NRCE Racer") == position[RACER]);
    assert(library_index_find_code("NXXE NRCE") == -1 && library_index_find_code("NKT") == -1 && library_index_find_code("") == -1);
    // The European version when the American one is gone, then the hack
    library_check_set_missing(PATHS[KART_USA]);
    assert(library_index_find_code("NKTE") == position[KART_EU]);
    library_check_set_missing(PATHS[KART_EU]);
    assert(library_index_find_code("NKTE") == position[HACK]);
}

static void test_month (void) {
    const int names[] = { KART_USA, KART_EU, RACER, SHOOTER, PUZZLE, HACK };
    for (int i = 0; i < 6; i++) {
        file.facts[position[names[i]]].month = 12;
    }
    write_index(0);
    assert(loads());
    struct tm date = { .tm_year = 126, .tm_mon = 11, .tm_mday = 26, .tm_hour = 12 };
    time_t december = mktime(&date);
    for (int day = 0; day < 5; day++) {
        // Not the other version, and not the hack.
        assert(discover_month(december + (day * DAY), NULL, 0).count == 4);
    }
    shelf_t shelf = discover_month(december, NULL, 0), again = discover_month(december + 60, NULL, 0);
    assert(shelf.count == again.count && memcmp(shelf.games, again.games, shelf.count * sizeof(shelf.games[0])) == 0 && !contains(shelf, HACK));
    // Three are too few.
    shelf_t skip = { .count = 1, .games = { position[RACER] } };
    const shelf_t *skips[] = { NULL, &skip };
    assert(discover_month(december, skips, 2).count == 0 && discover_month(december, skips, 1).count == 4);
    assert(discover_month(december + (10 * DAY), NULL, 0).count == 0);
    assert(discover_month(1000, NULL, 0).count == 0);    // The clock is not set
}

void sound_poll_if_low (void) {}
bool sector_cache_make_directory (const char *path) { return false; }

/** With 4 MB, a list from a console with an Expansion Pak can be too large. It stays on the card. */
static void test_too_large (void) {
    struct stat before, after;
    write_index(0);
    assert(stat(FILE_NAME, &before) == 0);
    has_expansion_pak = false;
    memory = TAKEN_LATER + LOADED_FREE_4MB;
    assert(loads() && !library_index_does_not_fit());
    memory--;
    assert(!loads() && library_index_does_not_fit() && !loading.parts[0] && !loading.file);
    while (!library_check_poll(false));
    assert(library_check_has_left_out() && library_index_count() == 0);
    // Only the memory is short. A shorter list would not help.
    assert(!library_index_is_too_large() && strstr(library_check_why_empty(), "Turn off the music"));
    loading.header.text_size += LIST_MAX_4MB;
    assert(library_index_is_too_large() && strstr(library_check_why_empty(), "Delete library.idx"));
    loading.header.text_size -= LIST_MAX_4MB;
    assert(stat(FILE_NAME, &after) == 0 && after.st_size == before.st_size && after.st_ino == before.st_ino);
    // New games stop before a list gets too long to load, and a longer one from the card stays there
    memory = 1 << 30;
    assert(loads() && !library_index_is_full());
    file_text_size += LIST_MAX_4MB;
    assert(library_index_is_full());
    file_text_size -= LIST_MAX_4MB;
    loading.header.text_size = LIST_MAX_4MB - loading.header.count * (sizeof(library_game_t) + sizeof(library_facts_t));
    assert(has_room_for_file());
    loading.header.text_size++;
    assert(!has_room_for_file());
    // After read errors the header comes when the screen is there
    fail_every = 1;
    memory = LOADED_FREE_4MB;
    assert(!loads() && library_index_is_loading());
    fail_every = 0;
    while (library_index_is_loading()) library_index_continue();
    assert(library_index_count() == COUNT);
    has_expansion_pak = true;
    memory = 0;
    assert(loads());
    memory = 1 << 30;
    check = CHECK_WAITING;
    leaves_out = false;
}

int main (void) {
    char dir[] = "/tmp/menu_library_XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0 && mkdir("menu", 0700) == 0);
    make_index();
    test_file();
    test_paths();
    test_folder();
    test_damaged_files();
    test_shelves();
    test_month();
    test_tell_apart();
    test_read_errors();
    test_too_large();
    test_check();
    test_facts();
    test_find_code();
    unlink(FILE_NAME);
    library_index_load("");
    assert(rmdir("menu") == 0 && rmdir(dir) == 0);
    return 0;
}
