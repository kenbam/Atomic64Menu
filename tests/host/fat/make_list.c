// Makes library.idx with the code of the menu, on a card in memory. See test_make_list.py.
//
// make_list FILES RESULT TYPE CLUSTER [OPTION...]: puts the files on a new card (fat or exfat), turns the menu on, and
// writes what menu/library.idx is then to RESULT. The numbers in the files are in the byte order of the PC.
#include <strings.h>

#include "sim_card.h"

static unsigned long long fake_time;
#define get_ticks_us() (fake_time += 50)

static bool has_expansion = true;
static size_t memory_limit = SIZE_MAX;
static bool is_memory_expanded (void) { return has_expansion; }
bool memory_is_free (size_t bytes) { return bytes < memory_limit; }

void sound_poll_if_low (void) {}
bool sound_allows_card_work (int *waited) { return (*waited)++ % 3 == 2; }
uint32_t sector_cache_get_failures (void) { return (fail_read >= 0 && reads > fail_read) + (outage_start >= 0 && commands > outage_start); }
static char note[64];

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

/** Returns false if it did not end. */
static bool run (int polls_max) {
    library_index_load("sd:/");
    CHECK(!library_index_is_loading());
    library_check_init("sd:/");
    for (polls = 0; polls < polls_max; polls++) {
        if (library_check_poll(false)) {
            return true;
        }
    }
    return false;
}

static void turn_off (void) {
    library_check_stop();
    check = CHECK_WAITING;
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

/** The folder ends in the middle, because its next cluster is wrong. */
static void damage_folder (const char *path) {
    DIR folder;
    CHECK(fs.fs_type == FS_FAT32 && f_opendir(&folder, path) == FR_OK);
    uint32_t bad = 1;
    memcpy(&card[(fs.fatbase * SECTOR) + (folder.obj.sclust * 4)], &bad, sizeof(bad));
    f_closedir(&folder);
}

int main (int argc, char **argv) {
    CHECK(argc >= 5);
    contents = malloc(CARD_SECTORS * SECTOR);
    bool fragmented = false, faults = false;
    const char *damaged = NULL;
    for (int i = 5; i < argc; i++) {
        fragmented |= strcmp(argv[i], "fragmented") == 0;
        faults |= strcmp(argv[i], "faults") == 0;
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
    turn_on();
    CHECK(run(IS_NEVER));
    library_check_take_result(note, sizeof(note));
    bool is_full = library_check_has_left_out();
    printf("%d games, %d gone, %d reads, %d writes, %d polls, \"%s\"%s\n", library_index_count(), missing_count, reads, writes, polls, note, is_full ? ", some left out" : "");
    turn_off();
    write_result(argv[2]);
    // With nothing new, nothing is written.
    turn_on();
    CHECK(run(IS_NEVER));
    CHECK(writes == 0 && !library_check_take_result(note, sizeof(note)) && library_check_has_left_out() == is_full);
    printf("again: %d reads, %d polls\n", reads, polls);
    return 0;
}
