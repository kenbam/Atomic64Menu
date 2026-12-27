// The first start of a game makes its save file. Power cuts and errors of the card at every sector, for every size of save.
#include "sim_card.h"
#include "menu/path.c"
#include "utils/fs.c"
#include "utils/safe_file.c"
#include "utils/blank_save.c"

#define OTHERS      (24)
#define OTHER_SIZE  (600)
#define SIZES       (5)

static const int sizes[SIZES] = { 512, 2 * 1024, 32 * 1024, 96 * 1024, 128 * 1024 };
static const char *names[] = { "Short.sav", "A name of middle length.sav", "A long name that needs some more entries in the folder of the saves.sav" };

void sound_poll_if_low (void) {}

bool sector_cache_make_directory (const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}

static uint8_t data[64 * 1024];

static void create (const char *path, int size, uint8_t value) {
    memset(data, value, size);
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(data, 1, size, f) == (size_t)size && fclose(f) == 0);
}

static void get_other (char *path, int i, const char *name) {
    snprintf(path, 120, "sd:/saves/%02d %s", i, name);
}

static void format (BYTE type, int others, const char *name) {
    card_sectors = 70000;
    memset(card, 0, (size_t)card_sectors * SECTOR);
    remember_card();
    MKFS_PARM options = { .fmt = type | FM_SFD, .au_size = type == FM_EXFAT ? 4096 : 512, .n_fat = 1 };
    CHECK(f_mount(&fs, "", 0) == FR_OK && f_mkfs("", &options, data, sizeof(data)) == FR_OK);
    turn_on();
    CHECK(f_mkdir("/saves") == FR_OK);
    char path[120];
    for (int i = 0; i < others; i++) {
        get_other(path, i, name);
        create(path, OTHER_SIZE, i + 1);
    }
}

static int64_t size_of (const char *path) {
    int64_t size;
    file_state_t state = file_get_state(path, &size);
    return state == FILE_FOUND ? size : state == FILE_MISSING ? -1 : -2;
}

/** The other saves are as before, and no file has a name that nobody gave it. */
static void check_others (int others, const char *name, const char *save) {
    char path[120];
    for (int i = 0; i < others; i++) {
        get_other(path, i, name);
        FILE *f = fopen(path, "rb");
        CHECK(f && fread(data, 1, OTHER_SIZE + 1, f) == OTHER_SIZE);
        fclose(f);
        for (int j = 0; j < OTHER_SIZE; j++) {
            CHECK(data[j] == i + 1);
        }
    }
    DIR dir;
    FILINFO info;
    int count = 0;
    CHECK(f_opendir(&dir, "/saves") == FR_OK);
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0]) {
        count += strcmp(info.fname, strrchr(save, '/') + 1) != 0;
    }
    f_closedir(&dir);
    CHECK(count == others);
}

static void start (const char *path, int size) {
    CHECK(blank_save_make_if_missing(path, size) && size_of(path) == size && blank_save_is(path));
}

/** The sectors in the middle of a large save are all alike. */
static int next_step (int step, int total) {
    return step == 12 && total > 36 ? total - 12 : step + 1;
}

static int count_writes (const char *path, int size) {
    writes = 0;
    start(path, size);
    int total = writes;
    restore_card();
    turn_on();
    return total;
}

/** Cut the power at every sector, and start again. With two cuts, the second start is cut at every sector too. */
static void check_cuts (BYTE type, const char *path, int size, int others, const char *name, bool twice) {
    remember_card();
    int total = count_writes(path, size);
    for (int step = 0, second = -1;; ) {
        writes = 0;
        writes_until_cut = step;
        blank_save_make_if_missing(path, size);
        bool cut = !power;
        turn_on();
        bool second_cut = false;
        if (cut && twice) {
            writes_until_cut = ++second;
            blank_save_make_if_missing(path, size);
            second_cut = !power;
            turn_on();
        }
        if (type == FM_FAT32) {
            check_others(others, name, path);
        }
        // On exFAT, half an entry can be left. Without it, or on FAT32, the next start has to work.
        if (type == FM_FAT32 || size_of("sd:/saves/none") == -1) {
            start(path, size);
            check_others(others, name, path);
        } else if (blank_save_make_if_missing(path, size)) {
            CHECK(size_of(path) == size);
        }
        restore_card();
        turn_on();
        if (!cut) {
            break;
        }
        if (!second_cut) {
            step = next_step(step, total);
            second = -1;
        }
    }
}

static void check_errors (const char *path, int size, int others, const char *name) {
    remember_card();
    int total = count_writes(path, size);
    for (int step = 0;; step = next_step(step, total)) {
        writes = 0;
        fail_write = step;
        bool ok = blank_save_make_if_missing(path, size);
        bool failed = writes > step;
        CHECK(!ok || size_of(path) == size);
        turn_on();
        start(path, size);
        check_others(others, name, path);
        restore_card();
        turn_on();
        if (!failed) {
            CHECK(ok);
            break;
        }
    }
}

static void check_short_files (BYTE type, const char *path, int size, int others, const char *name) {
    const int lengths[] = { 0, 1, size / 2, size - 1 };
    for (int i = 0; i < 4; i++) {
        create(path, lengths[i] > (int)sizeof(data) ? (int)sizeof(data) : lengths[i], 0xFF);
        if (size <= 2 * 1024) {
            check_cuts(type, path, size, others, name, false);
        }
        start(path, size);
        remove(path);
    }
    // Contents stay, also with one byte that isn't 0xFF at the end.
    create(path, size / 2 - 1, 0xFF);
    FIL file;
    UINT done;
    CHECK(f_open(&file, fat_path(path), FA_WRITE | FA_OPEN_APPEND) == FR_OK && f_write(&file, "x", 1, &done) == FR_OK && f_close(&file) == FR_OK);
    writes = 0;
    CHECK(!blank_save_is(path) && !blank_save_make_if_missing(path, size) && size_of(path) == size / 2);
    // Too long, and a save that is in use
    CHECK(!blank_save_make_if_missing(path, size / 4) && blank_save_make_if_missing(path, size / 2));
    CHECK(writes == 0 && size_of(path) == size / 2);
    remove(path);
}

int main (void) {
    for (int exfat = 0; exfat < 2; exfat++) {
        BYTE type = exfat ? FM_EXFAT : FM_FAT32;
        for (int i = 0; i < 3; i++) {
            char path[120];
            snprintf(path, sizeof(path), "sd:/saves/%s", names[i]);
            // The entry of the new file comes to another place in the sector each time.
            for (int others = OTHERS - 16; others < OTHERS; others++) {
                snprintf(situation, sizeof(situation), "%s, %s, %d others", exfat ? "exFAT" : "FAT32", names[i], others);
                format(type, others, names[i]);
                check_cuts(type, path, sizes[0], others, names[i], true);
                check_cuts(type, path, sizes[1], others, names[i], false);
            }
            for (int j = 0; j < SIZES; j++) {
                snprintf(situation, sizeof(situation), "%s, %s, %d bytes", exfat ? "exFAT" : "FAT32", names[i], sizes[j]);
                check_cuts(type, path, sizes[j], OTHERS - 1, names[i], false);
                check_short_files(type, path, sizes[j], OTHERS - 1, names[i]);
                if (!exfat) {
                    check_errors(path, sizes[j], OTHERS - 1, names[i]);
                }
            }
        }
    }

    snprintf(situation, sizeof(situation), "full card");
    format(FM_FAT32, 1, names[0]);
    FIL file;
    CHECK(f_open(&file, "/full", FA_WRITE | FA_CREATE_NEW) == FR_OK);
    CHECK(f_lseek(&file, (FSIZE_t)(fs.free_clst - 20) * SECTOR) == FR_OK && f_close(&file) == FR_OK);
    CHECK(!blank_save_make_if_missing("sd:/saves/Short.sav", sizes[2]) && size_of("sd:/saves/Short.sav") == -1);
    start("sd:/saves/Short.sav", sizes[1]);
    return 0;
}
