// Makes library.idx with the code of the menu, on a card in memory. See test_make_list.py.
//
// make_list FILES RESULT TYPE CLUSTER [OPTION...]: puts the files on a new card (fat or exfat), turns the menu on, and
// writes what menu/library.idx is then to RESULT. The numbers in the files are in the byte order of the PC.
#include <strings.h>

#include "sim_card.h"

static unsigned long long fake_time;
static int clock_step = 50;
#define get_ticks_us() (fake_time += clock_step)

static bool has_expansion = true;
static size_t memory_limit = SIZE_MAX;
static bool is_memory_expanded (void) { return has_expansion; }
bool memory_is_free (size_t bytes) { return bytes < memory_limit; }
size_t memory_left (void) { return memory_limit; }

void sound_poll_if_low (void) {}
bool sound_allows_card_work (int *waited) { return (*waited)++ % 3 == 2; }
uint32_t sector_cache_get_failures (void) { return (fail_read >= 0 && reads > fail_read) + (outage_start >= 0 && commands > outage_start); }
void sector_cache_leave_stream (bool leave) {}
static int looks_for_room;
bool card_space_is_looking (void) { return looks_for_room > 0 && looks_for_room--; }
static char note[64];

/* Memory that runs out: at one allocation, from there on, or from there on only for large pieces */

static int allocations, fail_from = -1, fail_to = -1, writes_before;
static size_t fails_above;
static bool has_failed;

static bool has_no_memory (size_t size) {
    int allocation = allocations++;
    bool fails = fail_from >= 0 && allocation >= fail_from && allocation < fail_to && size > fails_above;
    writes_before = fails && !has_failed ? writes : writes_before;
    has_failed |= fails;
    return fails;
}

static void *test_malloc (size_t size) { return has_no_memory(size) ? NULL : malloc(size); }
static void *test_calloc (size_t count, size_t size) { return has_no_memory(count * size) ? NULL : calloc(count, size); }
static void *test_realloc (void *old, size_t size) { return has_no_memory(size) ? NULL : realloc(old, size); }
static void *test_memalign (size_t alignment, size_t size) { return has_no_memory(size) ? NULL : aligned_alloc(alignment, size); }
static char *test_strdup (const char *text) { return has_no_memory(strlen(text) + 1) ? NULL : strdup(text); }
static FILE *test_fopen (const char *path, const char *mode) {
    if (has_no_memory(1)) {
        errno = ENOMEM;
        return NULL;
    }
    return sim_fopen(path, mode);
}
#include <malloc.h>
#undef fopen
#undef strdup
#define malloc(size)                test_malloc(size)
#define calloc(count, size)         test_calloc(count, size)
#define realloc(old, size)          test_realloc(old, size)
#define memalign(alignment, size)   test_memalign(alignment, size)
#define strdup(text)                test_strdup(text)
#define fopen(path, mode)           test_fopen(path, mode)

bool sector_cache_make_directory (const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}

#include "utils/fs.c"
#include "utils/safe_file.c"
#include "menu/path.c"
#include "menu/game_name.c"
#include "menu/game_type.c"
#include "menu/rom_byte_order.c"
#include "menu/card_walk.c"
#include "menu/library_index.c"
#include "menu/library_check.c"
#include "menu/library_maker.c"
#include "menu/discover_shelves.c"

static uint8_t work[1 << 20];
static uint8_t *contents;

static void format (bool is_exfat, int cluster) {
    card_sectors = CARD_SECTORS;
    MKFS_PARM options = { .fmt = (is_exfat ? FM_EXFAT : cluster > 4096 ? FM_FAT : FM_FAT32) | FM_SFD, .au_size = cluster, .n_fat = 1 };
    CHECK(f_mount(&fs, "", 0) == FR_OK && f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    turn_on();
}

#undef fopen
#undef stat
/** FILES has the path, size and contents of each. A folder has a / at its end. */
static void fill_card (const char *files, bool fragmented) {
    FILE *in = fopen(files, "rb");
    CHECK(in);
    uint32_t lengths[2];
    while (fread(lengths, sizeof(lengths), 1, in) == 1) {
        char path[1024] = "/";
        size_t size = lengths[1], cluster = fs.csize * SECTOR;
        CHECK(lengths[0] < sizeof(path) - 1 && fread(&path[1], 1, lengths[0], in) == lengths[0]);
        CHECK(size <= CARD_SECTORS * SECTOR && fread(contents, 1, size, in) == size);
        snprintf(situation, sizeof(situation), "%.100s", path);
        if (path[lengths[0]] == '/') {
            path[lengths[0]] = '\0';
            CHECK(f_mkdir(path) == FR_OK);
            continue;
        }
        FIL file, between;
        UINT done;
        CHECK(f_open(&file, path, FA_WRITE | FA_CREATE_NEW) == FR_OK);
        CHECK(!fragmented || f_open(&between, "/between", FA_WRITE | FA_OPEN_APPEND) == FR_OK);
        for (size_t at = 0; at < size; at += cluster) {
            size_t part = size - at < cluster ? size - at : cluster;
            CHECK(f_write(&file, &contents[at], part, &done) == FR_OK && done == part);
            if (fragmented) {
                CHECK(f_write(&between, contents, cluster, &done) == FR_OK && done == cluster);
            }
        }
        CHECK(f_close(&file) == FR_OK && (!fragmented || f_close(&between) == FR_OK));
    }
    fclose(in);
}

static int polls;
static bool shows_discover;

/** What the Discover tab does while the list grows. AddressSanitizer looks at the numbers. `old` is from an earlier frame. */
static void show_discover (void) {
    static played_list_t *old;
    static playtime_entry_t entries[LIBRARY_GAMES_MAX];
    if (!shows_discover || library_index_count() == 0) {
        return;
    }
    playtime_db_t playtime = { .entries = entries, .count = library_index_count() };
    bookkeeping_t bookkeeping = { 0 };
    for (int i = 0; i < library_index_count(); i++) {
        const library_game_t *game = library_index_get(i);
        CHECK(game->best < library_index_count());
        for (int k = 0; k < LIBRARY_SIMILAR; k++) {
            CHECK(game->similar[k] == LIBRARY_NO_GAME || game->similar[k] < library_index_count());
        }
        entries[i] = (playtime_entry_t) { .path = (char *)library_index_text(game->path), .total_seconds = 1000 + i, .last_played = 1 + i };
    }
    played_list_t *played = discover_get_played(&playtime, &bookkeeping);
    CHECK(played);
    for (int i = 0; i < 2; i++) {
        const played_list_t *list = i == 0 && old ? old : played;
        shelf_t shelf = discover_continue(list);
        discover_not_played(list, polls, (const shelf_t *[]) { &shelf }, 1);
        discover_forgotten(list, 1800000000, &shelf);
        discover_find_played(list, library_index_get(library_index_count() - 1)->best);
    }
    if (polls % 7 == 0 || !old) {
        free(old);
        old = played;
    } else {
        free(played);
    }
}

static int pause_at = -1;       // Another page needs the memory

/** Returns false if it did not end. */
static bool run (int polls_max) {
    library_index_load("sd:/");
    CHECK(!library_index_is_loading() || fail_from >= 0);
    library_check_init("sd:/");
    for (polls = 0; polls < polls_max; polls++) {
        if (polls == pause_at) {
            library_check_pause();
        }
        if (library_check_poll(false)) {
            return true;
        }
        show_discover();
    }
    return false;
}

static void turn_off (void) {
    library_check_stop();
    check = CHECK_WAITING;
    leaves_out = false;
    memset(&maker, 0, sizeof(maker));
    free(states);
    states = NULL;
    missing_count = 0;
}

static uint32_t checksum_of (const char *path) {
    FIL file;
    if (f_open(&file, path, FA_READ) != FR_OK) {
        return 0;
    }
    uint32_t checksum = FNV1A_32_OFFSET_BASIS;
    for (UINT done = 1; done > 0; ) {
        CHECK(f_read(&file, work, 4096, &done) == FR_OK);
        checksum = library_index_add_checksum(checksum, (uint32_t *)work, done / 4);
    }
    f_close(&file);
    return checksum;
}

static void write_result (const char *path) {
    FILE *out = fopen(path, "wb");
    FIL file;
    CHECK(out);
    if (f_open(&file, "/menu/library.idx", FA_READ) == FR_OK) {
        for (UINT done = 1; done > 0; ) {
            CHECK(f_read(&file, work, 4096, &done) == FR_OK && fwrite(work, 1, done, out) == done);
        }
        f_close(&file);
    }
    fclose(out);
}

#define IS_NEVER    (1 << 28)

/** Power cuts at each write, and read and write errors. After each, there is the old list or the new one, and the next start makes the new one. */
static void test_faults (void) {
    remember_card();
    uint32_t old = checksum_of("/menu/library.idx");
    turn_on();
    CHECK(run(IS_NEVER));
    int all_writes = writes, all_reads = reads, all_polls = polls;
    uint32_t new = checksum_of("/menu/library.idx");
    int gone = missing_count;
    int count = library_index_count() - missing_count;
    CHECK(new != old && new != 0);
    turn_off();
    restore_card();

    enum { CUT, WRITE_ERROR, READ_ERROR, OUTAGE, GAME_STARTS };
    int all[] = { all_writes, all_writes, all_reads, all_reads + all_writes, all_polls };
    for (int kind = CUT; kind <= GAME_STARTS; kind++) {
        int step = all[kind] / 400 + 1;
        for (int at = 0; at < all[kind]; at += step) {
            snprintf(situation, sizeof(situation), "fault %d at %d of %d", kind, at, all[kind]);
            turn_on();
            library_index_load("sd:/");
            *(kind == CUT ? &writes_until_cut : kind == WRITE_ERROR ? &fail_write : kind == READ_ERROR ? &fail_read : &outage_start) = kind == GAME_STARTS ? -1 : at;
            commands = reads = writes = 0;
            outage_end = IS_NEVER;
            library_check_init("sd:/");
            for (int i = 0; i < 100000 && !library_check_poll(false) && !(kind == GAME_STARTS && i == at); i++);
            CHECK(missing_count <= gone);    // What can't be read is not gone.
            turn_off();
            turn_on();
            uint32_t now = checksum_of("/menu/library.idx");
            CHECK(now == old || now == new || now == 0);
            // Between the two names. The next start finds the new one.
            library_index_load("sd:/");
            CHECK(old == 0 || library_index_count() > 0);
            CHECK(run(IS_NEVER));
            CHECK(library_index_count() - missing_count == count);
            CHECK(checksum_of("/menu/library.idx") == new);
            turn_off();
            restore_card();
        }
    }
    printf("%d writes, %d reads, %d polls\n", all_writes, all_reads, all_polls);
}

/** Nothing on the card changed. Whatever can't be read, for a moment or for good, no game is gone and the list stays as it is. */
static void test_unreadable (void) {
    uint32_t old = checksum_of("/menu/library.idx");
    turn_on();
    CHECK(run(IS_NEVER) && missing_count == 0 && writes == 0);
    int all_reads = reads, count = library_index_count(), failures = 0;
    turn_off();
    enum { ONCE, STAYS, OUTAGE, KINDS };
    for (int kind = ONCE; kind < KINDS; kind++) {
        for (int at = 0; at < all_reads; at++) {
            snprintf(situation, sizeof(situation), "unreadable %d at %d of %d", kind, at, all_reads);
            turn_on();
            *(kind == OUTAGE ? &outage_end : &fail_read) = at;
            outage_start = kind == OUTAGE ? 0 : -1;
            fail_stays = kind == STAYS;
            commands = 0;
            library_index_load("sd:/");
            library_check_init("sd:/");
            for (int i = 0; i < 100000 && !library_check_poll(false); i++);
            CHECK(missing_count == 0 && writes == 0);
            CHECK(library_index_count() == count || library_index_count() == 0);
            failures += failed_count > 0;
            turn_off();
            turn_on();
            CHECK(checksum_of("/menu/library.idx") == old);
        }
    }
    printf("%d reads, a folder failed %d times\n", all_reads, failures);
    CHECK(failures > 0);
}

/** As if the card or the file was another one now. */
static void change_known (bool only_groups) {
    FIL file;
    FILINFO info;
    CHECK(f_open(&file, "/menu/games.idx", FA_READ) == FR_OK && f_stat("/menu/games.idx", &info) == FR_OK);
    for (FSIZE_t at = 0; at < info.fsize; at += SECTOR) {
        BYTE data[SECTOR];
        UINT done;
        CHECK(f_lseek(&file, at) == FR_OK && f_read(&file, data, 1, &done) == FR_OK && done == 1);
        LBA_t sector = file.sect;
        memcpy(data, &card[sector * SECTOR], SECTOR);
        for (FSIZE_t i = at < sizeof(known_header_t) ? sizeof(known_header_t) : at; i < at + SECTOR && i < info.fsize; i++) {
            size_t game = (i - sizeof(known_header_t)) / sizeof(known_t), byte = (i - sizeof(known_header_t)) % sizeof(known_t);
            bool is_group = game < known.header.count && byte / sizeof(uint16_t) == offsetof(known_t, group) / sizeof(uint16_t);
            data[i - at] = is_group || !only_groups ? 0xEE : data[i - at];
        }
        CHECK(disk_write(0, data, sector, 1) == RES_OK);
    }
    f_close(&file);
}

/** games.idx changes after it was checked. Then nothing is saved, and the next start makes the new list. */
static void test_known_changes (void) {
    remember_card();
    uint32_t old = checksum_of("/menu/library.idx");
    turn_on();
    CHECK(run(IS_NEVER));
    uint32_t new = checksum_of("/menu/library.idx");
    int all_polls = polls, kept = 0;
    turn_off();
    restore_card();
    CHECK(new != old);
    for (int at = 0; at < 2 * all_polls; at++) {
        snprintf(situation, sizeof(situation), "games.idx changes at %d of %d", at, 2 * all_polls);
        turn_on();
        library_index_load("sd:/");
        library_check_init("sd:/");
        bool was_checked = false;
        for (int i = 0; !library_check_poll(false); i++) {
            if (i == at / 2) {
                was_checked = known.is_good;
                change_known(at % 2);
            }
        }
        uint32_t now = checksum_of("/menu/library.idx");
        kept += now == old;
        // Before that, games.idx is just a bad file.
        CHECK(now == old || now == new || !was_checked);
        CHECK(old == 0 || library_index_count() - missing_count > 0);
        turn_off();
        restore_card();
        turn_on();
        CHECK(run(IS_NEVER) && checksum_of("/menu/library.idx") == new);
        turn_off();
        restore_card();
    }
    printf("games.idx changed at %d times, the old list stayed %d times\n", 2 * all_polls, kept);
    CHECK(kept > 0);
}

/** The new file is not what was written, or the card gets full. Then the old list stays, and the next start makes the new one. */
static void test_bad_file (void) {
    remember_card();
    uint32_t old = checksum_of("/menu/library.idx");
    turn_on();
    library_index_load("sd:/");
    library_check_init("sd:/");
    static int file_writes[4096];
    int count = 0;
    for (bool done = false; !done; ) {
        bool is_file = maker.work == WORK_WRITE || maker.work == WORK_WRITE_HEADER;
        int first = writes;
        done = library_check_poll(false);
        for (int i = first; is_file && i < writes; i++) {
            CHECK(count < 4096);
            file_writes[count++] = i;
        }
    }
    uint32_t new = checksum_of("/menu/library.idx");
    FILINFO info;
    CHECK(old != 0 && new != old && f_stat("/menu/library.idx", &info) == FR_OK && count >= (int)(info.fsize / SECTOR));
    int clusters = (info.fsize + (fs.csize * SECTOR) - 1) / (fs.csize * SECTOR), kept = 0;
    turn_off();
    restore_card();

    for (int at = 0; at < 2 * count; at++) {
        snprintf(situation, sizeof(situation), "bad write %d of %d", at, 2 * count);
        turn_on();
        library_index_load("sd:/");
        writes = 0;
        bad_write = file_writes[at / 2];
        bad_write_is_lost = at % 2;
        library_check_init("sd:/");
        while (!library_check_poll(false)) { }
        turn_off();
        turn_on();
        // A lost write that would not have changed anything is not an error.
        uint32_t now = checksum_of("/menu/library.idx");
        CHECK(now == old || now == new);
        kept += now == old;
        CHECK(run(IS_NEVER) && checksum_of("/menu/library.idx") == new);
        turn_off();
        restore_card();
    }
    CHECK(kept >= count);

    for (int room = 0; room < clusters; room++) {
        snprintf(situation, sizeof(situation), "room for %d of %d clusters", room, clusters);
        turn_on();
        DWORD free_clusters;
        FATFS *volume;
        FIL file;
        CHECK(f_getfree("", &free_clusters, &volume) == FR_OK && f_open(&file, "/full", FA_WRITE | FA_CREATE_NEW) == FR_OK);
        FSIZE_t size = (FSIZE_t)(free_clusters - room) * fs.csize * SECTOR;
        CHECK(f_lseek(&file, size) == FR_OK && f_tell(&file) == size && f_close(&file) == FR_OK);
        CHECK(run(IS_NEVER));
        turn_off();
        turn_on();
        CHECK(checksum_of("/menu/library.idx") == old);
        CHECK(f_unlink("/full") == FR_OK && run(IS_NEVER) && checksum_of("/menu/library.idx") == new);
        turn_off();
        restore_card();
    }
    printf("%d bad writes, the old list stayed %d times. %d full cards\n", 2 * count, kept, clusters);
}

static int library_index_find_key (uint64_t key) {
    int place = find_place(key);
    return place < all_count && library_index_get(by_key[place])->key == key ? by_key[place] : -1;
}

/** At every single allocation. The list on the card stays, byte for byte, or gets its new games and loses nothing. */
static void test_memory (void) {
    remember_card();
    uint32_t old = checksum_of("/menu/library.idx");
    turn_on();
    library_index_load("sd:/");
    int old_count = library_index_count();
    struct { uint64_t key; uint8_t suggest; } *before = calloc(old_count, sizeof(*before));
    for (int i = 0; i < old_count; i++) {
        before[i].key = library_index_get(i)->key;
        before[i].suggest = library_index_get(i)->suggest;
    }
    allocations = 0;
    CHECK(run(IS_NEVER));
    int all = allocations, kept = 0;
    for (int i = 0; i < old_count; i++) {
        // Only of the games that are still there
        before[i].key = library_check_is_missing(i) ? 0 : before[i].key;
    }
    uint32_t new = checksum_of("/menu/library.idx");
    CHECK(old_count > 0 && new != old && new != 0);
    turn_off();
    restore_card();

    static const struct { int length; size_t above; } kinds[] = { { 1, 0 }, { 3, 0 }, { IS_NEVER, 0 }, { IS_NEVER, 1000 }, { IS_NEVER, 8000 } };
    for (size_t kind = 0; kind < sizeof(kinds) / sizeof(kinds[0]); kind++) {
        for (int at = 0; at < all; at++) {
            snprintf(situation, sizeof(situation), "no memory %zu at %d of %d", kind, at, all);
            turn_on();
            allocations = 0;
            has_failed = false;
            fail_from = at;
            fail_to = at + kinds[kind].length;
            fails_above = kinds[kind].above;
            run(100000);
            // What was saved before that is complete.
            CHECK(!library_check_has_left_out() || writes == writes_before);
            turn_off();
            fail_from = -1;
            turn_on();
            uint32_t now = checksum_of("/menu/library.idx");
            CHECK(now != 0);
            kept += now == old;
            library_index_load("sd:/");
            for (int i = 0; i < old_count; i++) {
                int game = before[i].key ? library_index_find_key(before[i].key) : -1;
                CHECK(!before[i].key || (game >= 0 && library_index_get(game)->suggest == before[i].suggest));
            }
            CHECK(run(IS_NEVER));
            CHECK(!library_check_has_left_out());
            uint32_t end = checksum_of("/menu/library.idx");
            CHECK(end == new);
            turn_off();
            restore_card();
        }
    }
    free(before);
    printf("%d allocations, the old list stayed %d times\n", all, kept);
}

/** The folder ends in the middle, because its next cluster is wrong. */
static void damage_folder (const char *path) {
    DIR folder;
    CHECK(fs.fs_type == FS_FAT32 && f_opendir(&folder, path) == FR_OK);
    uint32_t bad = 1;
    memcpy(&card[(fs.fatbase * SECTOR) + (folder.obj.sclust * 4)], &bad, sizeof(bad));
    f_closedir(&folder);
}

/** More games come while the menu runs, so it searches again. A game that is only in a damaged folder stays in each list. */
static void test_search_again (void) {
    int gone = missing_count, old_count = library_index_count(), added = old_count + SAVE_EVERY;
    CHECK(gone > 0 && f_mkdir("/zz new") == FR_OK);
    char path[32];
    for (int i = 0; i < added; i++) {
        FIL file;
        UINT done;
        uint32_t codes[16] = { 0x40123780, [4] = 1000 + i, [5] = 5 };
        snprintf(path, sizeof(path), "/zz new/%d.z64", i);
        CHECK(f_open(&file, path, FA_WRITE | FA_CREATE_NEW) == FR_OK && f_write(&file, codes, sizeof(codes), &done) == FR_OK && f_close(&file) == FR_OK);
    }
    library_check_set_there(path);
    uint32_t before = checksum_of("/menu/library.idx");
    // A game starts after the first time that the list is saved, before the damaged folder.
    while (checksum_of("/menu/library.idx") == before) {
        CHECK(!library_check_poll(false));
    }
    CHECK(check == CHECK_WALKING && failed_count == 0);
    turn_off();
    turn_on();
    library_index_load("sd:/");
    CHECK(library_index_count() >= old_count + SAVE_EVERY);
}

int main (int argc, char **argv) {
    CHECK(argc >= 5);
    contents = malloc(CARD_SECTORS * SECTOR);
    bool fragmented = false, faults = false, memory = false, bad_file = false;
    bool again = false, unreadable = false, known_changes = false, once = false;
    const char *damaged = NULL;
    for (int i = 5; i < argc; i++) {
        fragmented |= strcmp(argv[i], "fragmented") == 0;
        faults |= strcmp(argv[i], "faults") == 0;
        memory |= strcmp(argv[i], "memory") == 0;
        again |= strcmp(argv[i], "again") == 0;
        once |= strcmp(argv[i], "once") == 0;
        pause_at = strncmp(argv[i], "pause=", 6) == 0 ? atoi(argv[i] + 6) : pause_at;
        known_changes |= strcmp(argv[i], "changes") == 0;
        unreadable |= strcmp(argv[i], "unreadable") == 0;
        bad_file |= strcmp(argv[i], "badfile") == 0;
        shows_discover |= strcmp(argv[i], "discover") == 0;
        clock_step = strcmp(argv[i], "slowly") == 0 ? 2000 : clock_step;
        has_expansion &= strcmp(argv[i], "4mb") != 0;
        memory_limit = strncmp(argv[i], "memory=", 7) == 0 ? (size_t)atoi(argv[i] + 7) : memory_limit;
        damaged = strncmp(argv[i], "damaged=", 8) == 0 ? argv[i] + 8 : damaged;
    }
    format(strcmp(argv[3], "exfat") == 0, atoi(argv[4]));
    fill_card(argv[1], fragmented);
    if (damaged) {
        damage_folder(damaged);
    }
    if (faults) {
        test_faults();
    }
    if (known_changes) {
        test_known_changes();
    }
    if (unreadable) {
        test_unreadable();
    }
    if (bad_file) {
        test_bad_file();
    }
    if (memory) {
        test_memory();
    }
    turn_on();
    CHECK(run(IS_NEVER));
    library_check_take_result(note, sizeof(note));
    bool is_full = library_check_has_left_out();
    printf("%d games, %d gone, %d reads, %d writes, %d polls, \"%s\"%s\n", library_index_count(), missing_count, reads, writes, polls, note, is_full ? ", some left out" : "");
    printf("%s\n", library_check_why_empty() ? library_check_why_empty() : "");
    if (again) {
        test_search_again();
        write_result(argv[2]);
        return 0;
    }
    turn_off();
    write_result(argv[2]);
    if (once) {
        return 0;
    }
    // With nothing new, nothing is written.
    turn_on();
    CHECK(run(IS_NEVER));
    CHECK(writes == 0 && !library_check_take_result(note, sizeof(note)) && library_check_has_left_out() == is_full);
    printf("again: %d reads, %d polls\n", reads, polls);
    return 0;
}
