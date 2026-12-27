// Folders with half an entry, as a power cut leaves them on exFAT, and folders and files whose chain of clusters is broken.
// libdragon stops the console on FR_INT_ERR. sim_card.h checks that it never gets that.
#include "sim_card.h"
#include "menu/path.c"
#include "utils/fs.c"

void sound_poll_if_low (void) {}

bool sector_cache_make_directory (const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}

static uint8_t work[64 * 1024];

static void create (const char *path, int size) {
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(work, 1, size, f) == (size_t)size && fclose(f) == 0);
}

static void format (BYTE type) {
    card_sectors = type == FM_EXFAT ? 16384 : CARD_SECTORS;
    memset(card, 0, sizeof(card));
    MKFS_PARM options = { .fmt = type | FM_SFD, .au_size = type == FM_EXFAT ? 4096 : 512, .n_fat = 1 };
    CHECK(f_mount(&fs, "", 0) == FR_OK && f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    turn_on();
    CHECK(f_mkdir("/games") == FR_OK && f_mkdir("/games/inside") == FR_OK && f_mkdir("/other") == FR_OK);
    char path[40];
    for (int i = 0; i < 40; i++) {
        snprintf(path, sizeof(path), "sd:/games/Game number %02d.z64", i);
        create(path, 3000);
    }
    create("sd:/other/file", 100);
}

/** Sector of an entry in the folder of the games. */
static uint8_t *find_entry (const char *path, int *offset) {
    FIL file;
    CHECK(f_open(&file, path, FA_READ) == FR_OK);
    LBA_t sector = fs.fs_type == FS_EXFAT ? 0 : file.dir_sect;
    if (sector) {
        *offset = (uint8_t *)file.dir_ptr - fs.win;
    } else {
        *offset = file.obj.c_ofs % SECTOR;
        sector = fs.database + (LBA_t)(file.obj.c_scl - 2) * fs.csize + file.obj.c_ofs / SECTOR;
    }
    CHECK(f_close(&file) == FR_OK);
    return card + sector * SECTOR;
}

static int count_games (directory_result_t *result, directory_t *directory) {
    int count = 0;
    *result = directory_first(directory, "sd:/games");
    for (; *result == DIRECTORY_MORE; *result = directory_next(directory)) {
        count++;
    }
    CHECK(!directory->state);
    return count;
}

/** Everything that the menu does with a file whose folder can't be searched to its end. */
static void check_file_calls (void) {
    struct stat st;
    int64_t size;
    CHECK(fopen("sd:/games/Game number 00.z64", "rb"));
    CHECK(file_get_state("sd:/games/Game number 00.z64", &size) == FILE_FOUND && size == 3000);
    CHECK(!fopen("sd:/games/new", "rb") && !fopen("sd:/games/new", "wb"));
    CHECK(!fopen("sd:/games/Game number 39.z64", "rb"));
    CHECK(file_get_state("sd:/games/new", NULL) == FILE_ERROR && !file_is_missing("sd:/games/new"));
    char *text;
    size_t length;
    CHECK(file_load("sd:/games/new", 100, &text, &length) == FILE_ERROR && !text);
    CHECK(!file_get_details("sd:/games/new", &st) && stat("sd:/games/new", &st) != 0 && remove("sd:/games/new") != 0);
    CHECK(!file_create("sd:/games/new") && !file_delete("sd:/games/new") && !file_rename("sd:/other/file", "sd:/games/new"));
    CHECK(directory_create("sd:/games/new/folder"));
    // The rest of the card works.
    CHECK(file_exists("sd:/other/file") && file_is_missing("sd:/other/new") && file_create("sd:/other/new") && file_delete("sd:/other/new"));
}

/** Reading a file searches its folder only once. */
static void check_load (void) {
    char *text;
    size_t size;
    memset(work, 'x', 3000);
    create("sd:/games/last.ini", 700);
    create("sd:/games/empty.ini", 0);
    turn_on();
    CHECK(file_get_state("sd:/games/last.ini", NULL) == FILE_FOUND);
    int search = reads;
    turn_on();
    CHECK(file_load("sd:/games/last.ini", 700, &text, &size) == FILE_FOUND && size == 700 && strlen(text) == 700);
    CHECK(reads <= search + 4);     // The contents and the FAT
    free(text);
    CHECK(file_load("sd:/games/last.ini", 699, &text, &size) == FILE_FOUND && !text && size > 699);
    CHECK(file_load("sd:/games/empty.ini", 700, &text, &size) == FILE_FOUND && text && !text[0] && size == 0);
    free(text);
    CHECK(file_load("sd:/games/new.ini", 700, &text, &size) == FILE_MISSING && !text);
    CHECK(file_load("sd:/new/new.ini", 700, &text, &size) == FILE_MISSING && !text);
    turn_on();
    fail_read = search;
    CHECK(file_load("sd:/games/last.ini", 700, &text, &size) == FILE_FOUND && !text);
    turn_on();
    fail_read = reads;
    CHECK(file_load("sd:/games/last.ini", 700, &text, &size) == FILE_ERROR && !text);
    turn_on();
    CHECK(file_delete("sd:/games/last.ini") && file_delete("sd:/games/empty.ini"));
}

static void check_told (const char *path) {
    const char *damaged = directory_take_damaged();
    CHECK(damaged && strcmp(damaged, path) == 0);
}

int main (void) {
    directory_t directory;
    directory_result_t result;
    int offset;

    snprintf(situation, sizeof(situation), "exFAT, half an entry");
    format(FM_EXFAT);
    check_load();
    CHECK(count_games(&result, &directory) == 41 && result == DIRECTORY_COMPLETE);
    CHECK(directory_first(&directory, "sd:/missing") == DIRECTORY_MISSING && !directory_take_damaged());
    CHECK(directory_first(&directory, "sd:/bad*name") == DIRECTORY_ERROR && directory.has_bad_name && !directory.is_damaged);
    uint8_t *entry = find_entry("/games/Game number 20.z64", &offset);
    entry[(offset + 32) % SECTOR + (offset + 32) / SECTOR * SECTOR] = 0;     // The one with the size
    turn_on();
    CHECK(count_games(&result, &directory) == 21 && result == DIRECTORY_ERROR && directory.is_damaged);
    check_told("/games");
    CHECK(!directory_take_damaged());
    count_games(&result, &directory);
    check_file_calls();
    CHECK(!directory_take_damaged());       // Only once

    // The damaged folder is the one above.
    CHECK(f_mkdir("/menu") == FR_OK && f_mkdir("/menu/a") == FR_OK && f_mkdir("/menu/last") == FR_OK);
    create("sd:/menu/a/file", 100);
    create("sd:/menu/z", 100);
    entry = find_entry("/menu/z", &offset);
    entry[(offset + 32) % SECTOR + (offset + 32) / SECTOR * SECTOR] = 0;
    turn_on();
    CHECK(file_get_state("sd:/menu/new/one/two", NULL) == FILE_ERROR);
    CHECK(directory_has_damaged());
    check_told("/menu");
    directory_add_damaged("0:menu/", 7);        // As FatFs gets some of its paths
    CHECK(!directory_has_damaged());
    CHECK(directory_open(&directory, "sd:/menu/new/one") == DIRECTORY_ERROR && directory.is_damaged && !directory.state);
    CHECK(!directory_exists("sd:/menu/new") && directory_exists("sd:/menu/a") && !directory_take_damaged());

    snprintf(situation, sizeof(situation), "FAT32, broken chain");
    format(FM_FAT32);
    check_load();
    FIL file;
    DIR games;
    CHECK(f_opendir(&games, "/games") == FR_OK && f_open(&file, "/other/file", FA_READ) == FR_OK);
    uint32_t *fat = (uint32_t *)(card + fs.fatbase * SECTOR);
    fat[games.obj.sclust] = 1;
    uint32_t chain = file.obj.sclust;
    f_close(&file);
    create("sd:/other/long", 3000);
    CHECK(f_open(&file, "/other/long", FA_READ) == FR_OK);
    chain = file.obj.sclust;
    f_close(&file);
    turn_on();
    int found = count_games(&result, &directory);
    CHECK(found > 0 && found < 41 && result == DIRECTORY_ERROR && directory.is_damaged);
    CHECK(!directory_take_damaged());       // The same path as above
    check_file_calls();
    // Reading, and writing over it
    fat[chain] = 1;
    turn_on();
    FILE *f = fopen("sd:/other/long", "rb");
    CHECK(f && fread(work, 1, 3000, f) < 3000 && ferror(f));
    fclose(f);
    CHECK(!fopen("sd:/other/long", "wb"));
    return 0;
}
