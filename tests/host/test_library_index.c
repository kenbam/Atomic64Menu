#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "menu/path.c"
#include "library_index.c"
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

// The index is sorted by key, so tests translate between the names above and positions.
static int position[COUNT];
static struct {
    header_t header;
    library_game_t games[COUNT];
    char texts[512];
} file;

static int by_key (const void *a, const void *b) {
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
    qsort(order, COUNT, sizeof(*order), by_key);
    for (int i = 0; i < COUNT; i++) {
        position[order[i]] = i;
    }
    file.header = (header_t) { .magic = INDEX_MAGIC, .count = COUNT, .text_size = 1 };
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
    size_t words = (COUNT * sizeof(library_game_t) + file.header.text_size) / 4;
    file.header.checksum = get_checksum((const uint32_t *)file.games, words);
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
    assert(library_index_find_title("sd:/USA/Racer.z64") != NULL && library_index_find_title("sd:/other.z64") == NULL);
    assert(strcmp(library_index_find_title("sd:/NUD-EFZE-USA.ndd"), "Expansion Kit") == 0);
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
    size_t full = sizeof(header_t) + COUNT * sizeof(library_game_t) + file.header.text_size;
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
    played_t *played = discover_get_played(&playtime, &bookkeeping);
    assert(played);

    // The versions of a game count together, and the one played last is shown.
    assert(played[position[KART_USA]].seconds == 800 && played[position[KART_EU]].seconds == 0);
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
        shelf_t shelf = discover_not_played(played, seed, NULL);
        assert(shelf.count == 5 && !contains(shelf, ZELDA) && !contains(shelf, KART_USA) && !contains(shelf, HACK) && !contains(shelf, UNKNOWN));

        shelf = discover_tonight(1, seed, NULL, NULL);
        assert(shelf.count == 4);
        for (int i = 0; i < shelf.count; i++) {
            for (int j = 0; j < i; j++) {
                assert(library_index_get(shelf.games[i])->genres != library_index_get(shelf.games[j])->genres);
            }
        }
        shelf = discover_tonight(4, seed, NULL, NULL);
        assert(shelf.count == 3 && !contains(shelf, ZELDA) && !contains(shelf, RACER) && contains(shelf, KART_USA) && contains(shelf, PUZZLE));
        assert(!contains(discover_tonight(4, seed, NULL, &recent), KART_USA));
        shelf_t again = discover_tonight(4, seed, NULL, NULL);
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

int main (void) {
    char dir[] = "/tmp/menu_library_XXXXXX";
    assert(mkdtemp(dir) && chdir(dir) == 0 && mkdir("menu", 0700) == 0);
    make_index();
    test_file();
    test_paths();
    test_damaged_files();
    test_shelves();
    unlink(FILE_NAME);
    library_index_load("");
    assert(rmdir("menu") == 0 && rmdir(dir) == 0);
    return 0;
}
