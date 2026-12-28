// Makes folders with and without collecting the empty sectors. Power goes off after every sector that is written, and every
// sector fails once. After a power cut both cards have to be the same, byte for byte.
#include <stdio.h>
#include <sys/mman.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#define SECTOR      (512)
#define CARD_SIZE   (5ull << 30)    // Only what is written takes memory
#define WRITES_MAX  (2000)

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #x, situation); exit(1); } } while (0)

static char situation[128];

#define FLASHCART_UTILS_H__
#define BACKGROUND_LOAD_H__
#define BACKGROUND_READ_H__
#define PhysicalAddr(p) (0u)
static void pi_dma_read_data_start (void *src, void *dst, size_t length) { abort(); }
static void pi_dma_read_data (void *src, void *dst, size_t length) { abort(); }
static void background_read_make_way (void) {}
#define FILE_SEEK_H__
static void file_seek_forget_all (void) {}
static void file_seek_card_read (LBA_t sector) {}
static void file_seek_card_written (LBA_t sector, UINT count) {}
static void background_load_forget_all (void) {}
static void background_load_card_written (LBA_t sector, UINT count) {}
static bool is_memory_expanded (void) { return true; }

#define BITMAP_MAX (64 * 1024 / 8)

static int stack_place;
static uint32_t stack_size;     // 0 leaves the stack alone

/** Leaves an FFOBJID with this size and the first cluster, wherever f_mkdir() has its own. It starts at one of two places in 16 bytes. */
static void __attribute__((noinline, no_sanitize("address"))) fill_stack (int place, uint32_t size) {
    uint32_t words[2048] __attribute__((aligned(16)));
    for (int i = 0; i < 2048; i++) {
        int part = (i + 2 * place) % 4;
        words[i] = part == offsetof(FFOBJID, sclust) / 4 % 4 ? 2 : part == offsetof(FFOBJID, objsize) / 4 % 4 ? size : 0;
    }
    asm volatile ("" : : "r" (words) : "memory");
}

static FRESULT make_with_full_stack (const char *path) {
    if (stack_size) {
        fill_stack(stack_place, stack_size);
    }
    return f_mkdir(path);
}

#define f_mkdir make_with_full_stack
#include "flashcart/sector_cache.c"
#undef f_mkdir

/* The card */

typedef struct {
    LBA_t sector;
    bool is_empty;
    uint8_t before[SECTOR];
} write_t;

static uint8_t *card;
static LBA_t card_sectors;
static bool recording;
static write_t record[WRITES_MAX];
static int writes, commands;
static int cut_at, fail_at;     // -1 for never
static bool power = true;

DWORD get_fattime (void) { return 0x5A210000; }
DSTATUS disk_status (BYTE drive) { return 0; }
DSTATUS __real_disk_initialize (BYTE drive) { return 0; }

DRESULT __real_disk_ioctl (BYTE drive, BYTE command, void *buffer) {
    if (command == GET_SECTOR_COUNT) {
        *(LBA_t *)buffer = card_sectors;
    } else if (command == GET_BLOCK_SIZE) {
        *(DWORD *)buffer = 1;
    }
    return RES_OK;
}

/** Local variables stay on the stack, as on the console. f_mkdir() finds there what the last function left. */
const char *__asan_default_options (void) { return "detect_stack_use_after_return=0"; }

DRESULT __real_disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    if (!power || sector + count > card_sectors) {
        return RES_ERROR;
    }
    memcpy(buffer, card + sector * SECTOR, count * SECTOR);
    return RES_OK;
}

DRESULT __real_disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    CHECK(sector + count <= card_sectors);
    commands++;
    for (UINT i = 0; i < count; i++) {
        uint8_t *target = card + (sector + i) * SECTOR;
        if (recording) {
            if (!power || writes == cut_at) {
                power = false;
                return RES_ERROR;
            }
            CHECK(writes < WRITES_MAX);
            record[writes].sector = sector + i;
            record[writes].is_empty = is_empty(buffer + i * SECTOR);
            memcpy(record[writes].before, target, SECTOR);
            if (writes++ == fail_at) {
                return RES_ERROR;
            }
        }
        memcpy(target, buffer + i * SECTOR, SECTOR);
    }
    return RES_OK;
}

DSTATUS disk_initialize (BYTE drive) { return __wrap_disk_initialize(drive); }
DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) { return __wrap_disk_read(drive, buffer, sector, count); }
DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) { return __wrap_disk_write(drive, buffer, sector, count); }
DRESULT disk_ioctl (BYTE drive, BYTE command, void *buffer) { return __wrap_disk_ioctl(drive, command, buffer); }

/* The tests */

static FATFS fs;
static uint8_t work[128 * 1024];

static void turn_on (void) {
    power = true;
    recording = false;
    __wrap_disk_initialize(0);
    CHECK(f_mount(&fs, "", 1) == FR_OK);
}

static void restore_card (void) {
    while (writes > 0) {
        writes--;
        memcpy(card + record[writes].sector * SECTOR, record[writes].before, SECTOR);
    }
}

/** Deleted files leave clusters behind that must not be taken for a folder. */
static void fill_free_clusters (void) {
    FIL file;
    UINT done;
    memset(work, 0xEE, sizeof(work));
    CHECK(f_open(&file, "/noise", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
    for (int i = 0; i < 16; i++) {
        CHECK(f_write(&file, work, sizeof(work), &done) == FR_OK && done == sizeof(work));
    }
    CHECK(f_close(&file) == FR_OK && f_unlink("/noise") == FR_OK);
}

static void prepare (BYTE format, uint32_t cluster) {
    MKFS_PARM options = { .fmt = format | FM_SFD, .au_size = cluster, .n_fat = 2 };
    CHECK(madvise(card, CARD_SIZE, MADV_DONTNEED) == 0);
    recording = false;
    CHECK(f_mount(&fs, "", 0) == FR_OK);
    CHECK(f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    turn_on();
    CHECK(fs.csize * SECTOR == cluster);
    CHECK(f_mkdir("/menu") == FR_OK);
    fill_free_clusters();
}

static FRESULT make (const char *path, bool collect, int cut, int fail) {
    turn_on();
    writes = commands = 0;
    cut_at = cut;
    fail_at = fail;
    recording = true;
    FRESULT result = collect ? (sector_cache_make_directory(path) ? FR_OK : FR_DISK_ERR) : f_mkdir(path);
    recording = false;
    CHECK(empty.count == 0 && !empty.collecting);
    return result;
}

/** The next try, in the same record, so that restore_card() goes back to the start. */
static bool make_again (const char *path, bool collect) {
    turn_on();
    fail_at = -1;
    recording = true;
    FRESULT result = collect ? (sector_cache_make_directory(path) ? FR_OK : FR_DISK_ERR) : f_mkdir(path);
    recording = false;
    return result == FR_OK || result == FR_EXIST;
}

static void check_is_empty (const char *path) {
    DIR dir;
    FILINFO info;
    CHECK(f_opendir(&dir, path) == FR_OK);
    CHECK(f_readdir(&dir, &info) == FR_OK && info.fname[0] == '\0');
    CHECK(f_closedir(&dir) == FR_OK);
}

/** The cache must not have anything older than the card. */
static void check_cache (void) {
    static uint8_t buffer[SECTOR];
    for (int i = 0; i < writes; i++) {
        CHECK(disk_read(0, buffer, record[i].sector, 1) == RES_OK);
        CHECK(memcmp(buffer, card + record[i].sector * SECTOR, SECTOR) == 0);
    }
}

/** Empty sectors in a row are written together. */
static int count_commands (void) {
    int expected = 0;
    for (int i = 0, run = 0; i < writes; i++) {
        bool goes_on = run > 0 && record[i].is_empty && record[i].sector == record[i - 1].sector + 1;
        run = !record[i].is_empty ? 0 : goes_on ? run + 1 : 1;
        expected += run % COMMAND_SECTORS == (run ? 1 : 0);
    }
    return expected;
}

/** Add files until the next entry needs another cluster. */
static void fill_folder (const char *folder) {
    cut_at = fail_at = -1;
    for (int i = 0;; i++) {
        DWORD before, after;
        FATFS *mounted;
        FIL file;
        char path[80];
        snprintf(path, sizeof(path), "%s/%d", folder, i);
        CHECK(f_getfree("", &before, &mounted) == FR_OK);
        writes = 0;
        recording = true;
        CHECK(f_open(&file, path, FA_WRITE | FA_CREATE_NEW) == FR_OK && f_close(&file) == FR_OK);
        recording = false;
        CHECK(f_getfree("", &after, &mounted) == FR_OK);
        if (after != before) {
            restore_card();     // One too many
            turn_on();
            return;
        }
    }
}

/** FatFs doesn't look at errors of the second FAT, and what was collected can be written together with it. */
static void test_ignored_error (void) {
    turn_on();
    LBA_t sector = fs.fatbase + fs.fsize - 1;
    CHECK(disk_read(0, fs.win, sector, 1) == RES_OK && is_empty(fs.win));
    fs.winsect = sector;
    fs.wflag = 1;
    writes = 0;
    cut_at = -1;
    fail_at = 0;
    recording = true;
    CHECK(!sector_cache_make_directory("/other"));
    recording = false;
    restore_card();
}

static void test (const char *path) {
    static LBA_t order[WRITES_MAX];
    static uint8_t after[WRITES_MAX][SECTOR];

    // The same sectors in the same order.
    CHECK(make(path, false, -1, -1) == FR_OK);
    int total = writes, single = commands;
    for (int i = 0; i < total; i++) {
        order[i] = record[i].sector;
    }
    restore_card();
    CHECK(make(path, true, -1, -1) == FR_OK);
    CHECK(writes == total && total > fs.csize);
    for (int i = 0; i < total; i++) {
        CHECK(record[i].sector == order[i]);
    }
    CHECK(commands == count_commands() && commands < single);
    check_cache();
    printf("%s: %d sectors, %d commands before, %d now\n", situation, total, single, commands);
    restore_card();

    for (int step = 0; step < total; step++) {
        FRESULT plain = make(path, false, step, -1);
        CHECK(writes == step);
        for (int i = 0; i < step; i++) {
            memcpy(after[i], card + order[i] * SECTOR, SECTOR);
        }
        restore_card();
        // FatFs doesn't look at errors of the second FAT.
        FRESULT result = make(path, true, step, -1);
        CHECK((result == FR_OK) == (plain == FR_OK) && writes == step);
        for (int i = 0; i < step; i++) {
            CHECK(record[i].sector == order[i] && memcmp(after[i], card + order[i] * SECTOR, SECTOR) == 0);
        }
        restore_card();
    }

    for (int step = 0; step < total; step++) {
        FRESULT plain = make(path, false, -1, step);
        bool plain_again = make_again(path, false);
        restore_card();
        FRESULT result = make(path, true, -1, step);
        CHECK((result == FR_OK) == (plain == FR_OK));
        check_cache();
        turn_on();
        if (result == FR_OK || f_stat(path, NULL) == FR_OK) {
            check_is_empty(path);
        }
        // Half of an entry on exFAT is beyond FatFs.
        bool again = make_again(path, true);
        CHECK(again == plain_again && (again || fs.fs_type == FS_EXFAT));
        if (again) {
            turn_on();
            check_is_empty(path);
        }
        restore_card();
    }
}

static void read_bitmap (uint8_t *bitmap) {
    memcpy(bitmap, card + fs.bitbase * SECTOR, (fs.n_fatent - 2) / 8);
}

/** No cluster that was in use may be free, neither now nor after the next writes. The new folder and its parent may keep one each. */
static void check_bitmap (const uint8_t *before) {
    static uint8_t after[BITMAP_MAX];
    for (int i = 0; i < 2; i++) {
        int kept = 0;
        read_bitmap(after);
        for (DWORD k = 0; k < (fs.n_fatent - 2) / 8; k++) {
            CHECK((before[k] & ~after[k]) == 0);
            kept += __builtin_popcount(after[k] & ~before[k]);
        }
        CHECK(kept <= 2);
        FIL file;
        // Not in the parent folder: after a cut, FatFs can't read half of an entry.
        CHECK(f_open(&file, "/next", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK && f_close(&file) == FR_OK);
    }
}

/** A file of this many clusters, or of all but one that are free. */
static void take_clusters (const char *path, DWORD count) {
    FIL file;
    DWORD unused;
    FATFS *mounted;
    CHECK(f_getfree("", &unused, &mounted) == FR_OK);
    FSIZE_t size = (FSIZE_t)(count ? count : unused - 1) * fs.csize * SECTOR;
    CHECK(f_open(&file, path, FA_WRITE | FA_CREATE_NEW) == FR_OK);
    CHECK(f_lseek(&file, size) == FR_OK && f_tell(&file) == size && f_close(&file) == FR_OK);
}

/** When f_mkdir() fails on exFAT, it frees clusters with variables that it never set, see tools/check_fatfs.sh. */
static void test_files_behind (uint32_t cluster) {
    static uint8_t before[BITMAP_MAX];
    static const uint32_t sizes[] = { 2, 64, 5000 };    // One sector of the bitmap has 4096 clusters
    for (int is_full = 0; is_full < 2; is_full++) {
        prepare(FM_EXFAT, cluster);
        turn_on();  // The files get the first free clusters
        fill_folder("/menu");
        take_clusters("/a", 1);
        take_clusters("/b", (fs.n_fatent - 2) * 3 / 4);
        if (is_full) {
            take_clusters("/c", 0);
        } else {
            CHECK(f_unlink("/a") == FR_OK);
        }
        turn_on();
        read_bitmap(before);
        for (int kind = 0; kind < 3 * 2; kind++) {
            bool more = true;
            // On a full card it also fails without an error of the card.
            for (int step = is_full ? -1 : 0; more; step++) {
                snprintf(situation, sizeof(situation), "exFAT, %u KB, files behind, full %d, kind %d, step %d",
                    (unsigned)cluster / 1024, is_full, kind, step);
                turn_on();
                writes = 0;
                cut_at = -1;
                fail_at = step;
                recording = true;
                stack_place = kind % 2;
                stack_size = sizes[kind / 2] * cluster;
                bool made = sector_cache_make_directory("/menu/new");
                stack_size = 0;
                more = step < 0 || writes > step;
                CHECK(is_full ? !made : more || made);
                fail_at = -1;
                check_bitmap(before);
                turn_on();
                recording = true;
                check_bitmap(before);
                recording = false;
                restore_card();
            }
        }
    }
}

/** What reads or syncs in between finds everything on the card. */
static void test_order (void) {
    static uint8_t zeros[SECTOR], other[SECTOR], buffer[SECTOR];
    LBA_t sector = card_sectors - 100;
    memset(card + sector * SECTOR, 0xEE, 40 * SECTOR);
    memset(other, 0x11, sizeof(other));
    empty.collecting = true;
    CHECK(disk_write(0, zeros, sector, 1) == RES_OK && disk_write(0, zeros, sector + 1, 1) == RES_OK);
    CHECK(card[sector * SECTOR] == 0xEE);
    CHECK(disk_read(0, buffer, sector + 1, 1) == RES_OK && buffer[0] == 0 && card[(sector + 1) * SECTOR] == 0);
    CHECK(disk_write(0, zeros, sector + 2, 1) == RES_OK && card[(sector + 2) * SECTOR] == 0xEE);
    CHECK(disk_ioctl(0, CTRL_SYNC, NULL) == RES_OK && card[(sector + 2) * SECTOR] == 0);
    // A gap, and a sector that isn't empty.
    CHECK(disk_write(0, zeros, sector + 5, 1) == RES_OK && disk_write(0, zeros, sector + 9, 1) == RES_OK);
    CHECK(card[(sector + 5) * SECTOR] == 0 && card[(sector + 9) * SECTOR] == 0xEE);
    CHECK(disk_write(0, other, sector + 10, 1) == RES_OK);
    CHECK(card[(sector + 9) * SECTOR] == 0 && card[(sector + 10) * SECTOR] == 0x11 && card[(sector + 11) * SECTOR] == 0xEE);
    empty.collecting = false;
    CHECK(disk_write(0, zeros, sector + 20, 1) == RES_OK && card[(sector + 20) * SECTOR] == 0);
}

int main (void) {
    card = mmap(NULL, CARD_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    CHECK(card != MAP_FAILED);
    // FAT32 has at least 65525 clusters. They can't be larger than 64 KB, those of exFAT can.
    static const struct { const char *name; BYTE format; uint32_t megabytes, cluster; } cards[] = {
        { "FAT32", FM_FAT32, 2200, 32 * 1024 }, { "FAT32", FM_FAT32, 4400, 64 * 1024 },
        { "FAT32", FM_FAT32, 300, 4 * 1024 }, { "exFAT", FM_EXFAT, 256, 4 * 1024 },
        { "exFAT", FM_EXFAT, 256, 32 * 1024 }, { "exFAT", FM_EXFAT, 256, 128 * 1024 },
    };
    static const char *paths[] = { "/pak", "/menu/Backups with a long name.folder" };
    for (size_t i = 0; i < sizeof(cards) / sizeof(cards[0]); i++) {
        card_sectors = (LBA_t)cards[i].megabytes * 2048;
        for (size_t k = 0; k < sizeof(paths) / sizeof(paths[0]); k++) {
            snprintf(situation, sizeof(situation), "%s, %u KB, %s", cards[i].name, (unsigned)cards[i].cluster / 1024, paths[k]);
            prepare(cards[i].format, cards[i].cluster);
            test(paths[k]);
        }
        if (cards[i].cluster <= 32 * 1024) {
            snprintf(situation, sizeof(situation), "%s, %u KB, full folder", cards[i].name, (unsigned)cards[i].cluster / 1024);
            fill_folder("/menu");
            fill_free_clusters();
            test("/menu/NEW");
        }
        if (cards[i].format == FM_FAT32) {
            test_ignored_error();
        }
        test_order();
        if (cards[i].format == FM_EXFAT && cards[i].cluster <= 32 * 1024) {
            test_files_behind(cards[i].cluster);
        }
    }
    return 0;
}
