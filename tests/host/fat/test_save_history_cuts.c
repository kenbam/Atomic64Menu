// Runs the save history and the change of the background picture on FatFs itself, on a card in memory. Power goes off after every single sector that is
// written, reads and writes fail, and the card fills up. After each of them everything on the card is checked.
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

#include <libdragon.h>
#include <fatfs/ff.h>
#include <fatfs/diskio.h>

#define SECTOR          (512)
#define CARD_SECTORS    (540000)
#define NOW             (1782655380)    // 2026-06-28 14:03 UTC

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #x, situation); exit(1); } } while (0)

static char situation[128];

/* The card */

static int card_sectors;
static uint8_t card[CARD_SECTORS * SECTOR];
static uint8_t original[CARD_SECTORS * SECTOR];     // only of the sectors that changed
static bool changed[CARD_SECTORS];
static int changed_list[CARD_SECTORS];
static int changed_count;
static int writes, reads;
static int writes_until_cut = -1;   // then nothing works any more
static int fail_write = -1, fail_read = -1;
static int commands, outage_start = -1, outage_end;     // in between everything fails
static bool power = true;

DWORD get_fattime (void) { return 0x5A210000; }
DSTATUS disk_initialize (BYTE drive) { return 0; }
DSTATUS disk_status (BYTE drive) { return 0; }

DRESULT disk_ioctl (BYTE drive, BYTE command, void *buffer) {
    if (command == GET_SECTOR_COUNT) {
        *(LBA_t *)buffer = card_sectors;
    } else if (command == GET_BLOCK_SIZE) {
        *(DWORD *)buffer = 1;
    }
    return RES_OK;
}

static bool in_outage (void) {
    int command = commands++;
    return outage_start >= 0 && command >= outage_start && command < outage_end;
}

DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    if (!power || in_outage() || reads++ == fail_read) {
        return RES_ERROR;
    }
    CHECK(sector + count <= (LBA_t)card_sectors);
    memcpy(buffer, card + sector * SECTOR, count * SECTOR);
    return RES_OK;
}

DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    CHECK(sector + count <= (LBA_t)card_sectors);
    if (in_outage()) {
        return RES_ERROR;
    }
    for (UINT i = 0; i < count; i++) {
        if (!power || writes == writes_until_cut) {
            power = false;
            return RES_ERROR;
        }
        if (writes++ == fail_write) {
            return RES_ERROR;
        }
        if (!changed[sector + i]) {
            changed[sector + i] = true;
            changed_list[changed_count++] = sector + i;
            memcpy(original + (sector + i) * SECTOR, card + (sector + i) * SECTOR, SECTOR);
        }
        memcpy(card + (sector + i) * SECTOR, buffer + i * SECTOR, SECTOR);
    }
    return RES_OK;
}

static void remember_card (void) {
    while (changed_count > 0) {
        changed[changed_list[--changed_count]] = false;
    }
}

static void restore_card (void) {
    while (changed_count > 0) {
        int sector = changed_list[--changed_count];
        memcpy(card + sector * SECTOR, original + sector * SECTOR, SECTOR);
        changed[sector] = false;
    }
}

static FATFS fs;

static void turn_on (void) {
    power = true;
    writes = reads = 0;
    writes_until_cut = fail_write = fail_read = outage_start = -1;
    CHECK(f_mount(&fs, "", 1) == FR_OK);
}

/* What libdragon's fat.c does */

static int set_errno (FRESULT result) {
    CHECK(result != FR_INT_ERR);    // libdragon stops the console
    errno = result == FR_NO_FILE || result == FR_NO_PATH ? ENOENT : result == FR_EXIST ? EEXIST : EIO;
    return result == FR_OK ? 0 : -1;
}

static const char *fat_path (const char *path) {
    return strncmp(path, "sd:", 3) == 0 ? path + 3 : path;
}

static ssize_t cookie_read (void *file, char *data, size_t size) {
    UINT done;
    return set_errno(f_read(file, data, size, &done)) ? -1 : (ssize_t)done;
}

static ssize_t cookie_write (void *file, const char *data, size_t size) {
    UINT done;
    return set_errno(f_write(file, data, size, &done)) ? 0 : (ssize_t)done;
}

static int cookie_seek (void *file, off64_t *offset, int origin) {
    CHECK(origin == SEEK_SET);
    return set_errno(f_lseek(file, *offset));
}

static int cookie_close (void *file) {
    int result = set_errno(f_close(file));
    free(file);
    return result;
}

static FILE *sim_fopen (const char *path, const char *mode) {
    BYTE flags = strcmp(mode, "rb") == 0 ? FA_READ : strcmp(mode, "wb") == 0 ? FA_WRITE | FA_CREATE_ALWAYS : FA_WRITE | FA_CREATE_NEW;
    FIL *file = calloc(1, sizeof(FIL));
    if (set_errno(f_open(file, fat_path(path), flags))) {
        free(file);
        return NULL;
    }
    return fopencookie(file, flags & FA_READ ? "rb" : "wb", (cookie_io_functions_t) { cookie_read, cookie_write, cookie_seek, cookie_close });
}

static int sim_stat (const char *path, struct stat *st) {
    FILINFO info;
    if (set_errno(f_stat(fat_path(path), &info))) {
        return -1;
    }
    *st = (struct stat) { .st_size = info.fsize, .st_mode = info.fattrib & AM_DIR ? S_IFDIR : S_IFREG };
    return 0;
}

#define fopen(path, mode)   sim_fopen(path, mode)
#define stat(path, st)      sim_stat(path, st)
#define remove(path)        set_errno(f_unlink(fat_path(path)))
#define mkdir(path, mode)   set_errno(f_mkdir(fat_path(path)))
void sound_poll_if_low (void) {}
bool sector_cache_make_directory (const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}

#include "menu/path.c"
#include "utils/fs.c"
#include "utils/safe_file.c"
#include "menu/save_history.c"
#include "menu/own_background.c"

/* The tests */

/** SHARE=1/4 runs every fourth group of tests, from the second on. A group starts with a new card. */
static bool in_share (void) {
    static int group = 0;
    int share = 0, shares = 1;
    if (getenv("SHARE")) {
        CHECK(sscanf(getenv("SHARE"), "%d/%d", &share, &shares) == 2 && share >= 0 && share < shares);
    }
    return group++ % shares == share;
}

static const char *game_name;
static char game_path[80];
static bool exfat;
static int damaged_folders;
static int faults_tried;
static int stopped;
static bool stop_twice;
static size_t save_size;
static int cluster;
static int stride;     // Most sectors of a large save are the same case
static uint8_t buffer[128 * 1024 + 1];
static const game_save_t *save;
static save_history_t history;

static bool keep (time_t now) {
    return save_history_keep(save, now) == SAVE_KEEP_OK;
}

/** Fill the buffer with the contents that belong to a number. */
static void make_contents (int number, size_t size) {
    uint32_t value = number * 7919 + 1;
    for (size_t i = 0; i < size; i++) {
        value = value * 1103515245 + 12345;
        buffer[i] = value >> 16;
    }
    buffer[0] = number;
}

static void write_contents (const char *path, int number, size_t size) {
    make_contents(number, size);
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(buffer, 1, size, f) == size);
    CHECK(fclose(f) == 0);
}

/** Get the number of the contents, or -1 for a missing file, or -2 for anything else. */
static int read_number (const char *path, size_t size) {
    static uint8_t actual[sizeof(buffer)];
    // On a damaged folder fopen would stop the console.
    file_state_t state = file_get_state(path, NULL);
    FILE *f = state == FILE_FOUND ? fopen(path, "rb") : NULL;
    if (!f) {
        return state == FILE_MISSING ? -1 : -2;
    }
    size_t length = fread(actual, 1, sizeof(actual), f);
    fclose(f);
    make_contents(actual[0], size);
    return length == size && actual[0] < 64 && memcmp(buffer, actual, size) == 0 ? actual[0] : -2;
}

static const char *with_end (const char *end) {
    static char path[100];
    snprintf(path, sizeof(path), "%s%s", game_path, end);
    return path;
}

static int read_copy (int index) {
    char folder[COPY_PATH_LENGTH], path[COPY_PATH_LENGTH];
    get_folder(save, folder);
    get_copy_path(folder, history.copies[index].name, path);
    return read_number(path, save_size);
}

/** Every copy that is offered has to be complete. Returns a bit for each contents. */
static uint64_t read_copies (void) {
    uint64_t found = 0;
    save_history_list(save, &history);
    for (int i = 0; i < history.count; i++) {
        int number = read_copy(i);
        CHECK(number >= 0);
        found |= 1ull << number;
    }
    return found;
}

/** New files get the clusters that are free, so data that is still in use but was freed is overwritten here. */
static void fill_first_clusters (int blocks) {
    FIL file;
    UINT done;
    memset(buffer, 0xEE, sizeof(buffer));
    fs.last_clst = 2;   // Start with the first ones
    CHECK(f_open(&file, "/noise", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
    FRESULT result = FR_OK;
    while (blocks-- > 0 && (result = f_write(&file, buffer, 128 * 1024, &done)) == FR_OK && done == 128 * 1024) {}
    CHECK(result == FR_OK && f_close(&file) == FR_OK);
    CHECK(f_unlink("/noise") == FR_OK);
}

static void fill_free_clusters (void) {
    // The large card is mostly empty.
    fill_first_clusters(card_sectors > 100000 ? 20 : card_sectors);
}

static void prepare (BYTE format, int copies, int fillers) {
    static uint8_t work[64 * 1024];
    MKFS_PARM options = { .fmt = format | FM_SFD, .au_size = cluster, .n_fat = 2 };
    memset(card, 0, (size_t)card_sectors * SECTOR);
    remember_card();
    CHECK(f_mount(&fs, "", 0) == FR_OK);
    CHECK(f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    turn_on();
    CHECK(f_mkdir("/games") == FR_OK && f_mkdir("/menu") == FR_OK);
    // Moves the entry of the save through the sectors of its directory.
    for (int i = 0; i < fillers; i++) {
        // As long as the name of the save, so that their entries cross the ends of sectors.
        char path[80];
        snprintf(path, sizeof(path), "sd:/games/%02d%s", i, game_name + 2);
        write_contents(path, 0, 1);
    }
    for (int i = 1; i <= copies; i++) {
        write_contents(game_path, i, save_size);
        CHECK(keep(NOW + i * 60));
        CHECK(read_copies() & (1ull << i));
    }
}

/** What a start does. */
static void check_present (int expected) {
    CHECK(safe_file_check(game_path, NULL, NULL) == FILE_FOUND);
    CHECK(read_number(game_path, save_size) == expected);
}

/** The save that was cut short has another name. A power cut can leave an empty file with the first one. */
static bool is_aside (void) {
    return read_number(with_end(".bak"), save_size / 2 + 7) == 20 || read_number(with_end(".bak2"), save_size / 2 + 7) == 20;
}

enum { CUT, FAILED_WRITE, FAILED_READ, FAULTS };

static void set_fault (int fault, int step) {
    int *when[] = { &writes_until_cut, &fail_write, &fail_read };
    writes = reads = 0;
    *when[fault] = step;
}

static bool fault_happened (int fault, int step) {
    faults_tried++;
    return fault == FAILED_READ ? reads > step : writes > step || !power;
}

static void clear_fault (void) {
    turn_on();
}

/** A new save, with 8 copies already there. */
static void test_keep (int fault) {
    write_contents(game_path, 20, save_size);
    uint64_t before = read_copies();
    CHECK(history.count == SAVE_HISTORY_COPIES);
    uint64_t oldest = 1ull << read_copy(history.count - 1);
    remember_card();
    for (int step = 0;; step += stride) {
        snprintf(situation, sizeof(situation), "keep, size %zu, fault %d, step %d", save_size, fault, step);
        set_fault(fault, step);
        bool ok = keep(NOW);
        bool happened = fault_happened(fault, step);
        clear_fault();

        check_present(20);
        uint64_t after = read_copies();
        // The oldest only goes when the new one is there.
        CHECK((after & (before & ~oldest)) == (before & ~oldest));
        CHECK((after & oldest) || (after & (1ull << 20)));
        CHECK(!ok || (after & (1ull << 20)));

        // The next start, and other files that are written after it.
        CHECK(keep(NOW));
        fill_free_clusters();
        after = read_copies();
        CHECK((after & (1ull << 20)) && history.count >= SAVE_HISTORY_COPIES && history.count <= SAVE_HISTORY_COPIES + 1);
        check_present(20);
        // One more puts the number of copies right.
        write_contents(game_path, 21, save_size);
        CHECK(keep(NOW));
        after = read_copies();
        CHECK(history.count == SAVE_HISTORY_COPIES && read_copy(0) == 21 && read_copy(1) == 20);
        restore_card();
        turn_on();
        if (!happened) {
            return;
        }
    }
}

/** Something goes wrong again while the next start finishes a put-back. */
static void test_second_fault (int wanted) {
    // The card as the first cut left it
    int count = changed_count;
    uint8_t *sectors = malloc(count * SECTOR);
    for (int i = 0; i < count; i++) {
        memcpy(sectors + i * SECTOR, card + changed_list[i] * SECTOR, SECTOR);
    }
    char first[sizeof(situation)];
    snprintf(first, sizeof(first), "%s", situation);
    uint64_t before = read_copies();
    for (int fault = 0; fault < FAULTS; fault++) {
        bool happened = true;
        for (int step = 0; happened; step += stride == 1 ? 1 : stride * 5) {
            snprintf(situation, sizeof(situation), "%.90s, then %d, %d", first, fault, step);
            set_fault(fault, step);
            save_keep_t kept = save_history_keep(save, NOW);
            happened = fault_happened(fault, step);
            clear_fault();
            CHECK(fault == CUT || kept == SAVE_KEEP_UNFINISHED || read_number(game_path, save_size) == wanted);
            CHECK(read_copies() == before);
            CHECK(keep(NOW) && read_number(game_path, save_size) == wanted);
            fill_free_clusters();
            CHECK(read_copies() == before);
            folder_t folder;
            set_folder(&folder, save);
            CHECK(read_folder(&folder) && folder.marker_count == 0);

            while (changed_count > count) {
                int sector = changed_list[--changed_count];
                memcpy(card + sector * SECTOR, original + sector * SECTOR, SECTOR);
                changed[sector] = false;
            }
            for (int i = 0; i < count; i++) {
                memcpy(card + changed_list[i] * SECTOR, sectors + i * SECTOR, SECTOR);
            }
            turn_on();
        }
    }
    free(sectors);
    snprintf(situation, sizeof(situation), "%s", first);
}

/**
 * Put the oldest copy back, while the present save has no copy yet.
 * `present` is -1 without a save, or -2 for one that was cut short.
 */
static void test_restore (int fault, int present) {
    if (present == -1) {
        CHECK(f_unlink(fat_path(game_path)) == FR_OK);
    } else if (present == -2) {
        write_contents(game_path, 20, save_size / 2 + 7);
    } else {
        write_contents(game_path, present, save_size);
    }
    uint64_t before = read_copies();
    save_copy_t oldest = history.copies[history.count - 1];
    int wanted = read_copy(history.count - 1);
    int second = read_copy(history.count - 2);
    remember_card();
    for (int step = 0;; step += stride) {
        snprintf(situation, sizeof(situation), "restore, name %.12s, cluster %d, size %zu, present %d, fault %d, step %d",
            game_name, cluster, save_size, present, fault, step);
        set_fault(fault, step);
        save_history_err_t err = save_history_restore(save, &oldest, NOW);
        bool happened = fault_happened(fault, step);
        clear_fault();
        CHECK(happened || err == SAVE_HISTORY_OK);

        if (exfat && fault == CUT && present < 0 && file_get_state(with_end(".bak99"), NULL) == FILE_ERROR) {
            // Half an entry in the folder of the saves. Only a save that is replaced in place avoids that.
            // Or a folder that grows. See below.
            CHECK(cluster == SECTOR || strlen(game_name) < 16 || strlen(game_name) > 22);
            CHECK(read_copies() == before);
            CHECK(!keep(NOW) || file_get_state(game_path, NULL) != FILE_ERROR);
            save_history_restore(save, &oldest, NOW);
            damaged_folders++;
            restore_card();
            turn_on();
            continue;
        }

        int number = read_number(game_path, save_size);
        bool aside = present == -2 && (read_number(game_path, save_size / 2 + 7) == 20 || is_aside());
        uint64_t after = read_copies();
        CHECK((after | (1ull << second)) == ((present < 0 ? 0 : after & (1ull << present)) | before));
        CHECK(after & (1ull << wanted));
        CHECK(present != -2 || aside);
        if (present >= 0) {
            CHECK(number == present || (after & (1ull << present)));
        }
        if (fault != CUT) {
            // What the player is told has to be true.
            CHECK(err != SAVE_HISTORY_OK || number == wanted);
            CHECK(err == SAVE_HISTORY_OK || err == SAVE_HISTORY_ERR_UNSURE || (present == -2 ? !is_aside() : number == present));
        }

        // Finishing changes nothing in the folder of the save, so one name and position is enough.
        if (stop_twice && fault == CUT && present >= 0 && number == -2) {
            stopped++;
            test_second_fault(wanted);
        }

        // The next start finishes it. A save that was cut short is left alone.
        // If nothing happened yet, the player can also try again at once.
        bool started = number != present || step % 2;
        bool kept = !started || keep(NOW);
        int next = read_number(game_path, save_size);
        CHECK(next == wanted || next == present);
        CHECK(kept || present == -2);
        CHECK(number == present || next == wanted || present < 0);

        if (started && next == present && !(read_copies() & (1ull << wanted))) {
            // It was the oldest, and the present save has a copy now.
            CHECK(present >= 0 && (read_copies() & (1ull << present)));
            restore_card();
            turn_on();
            continue;
        }

        // Do it again, and then undo it.
        err = save_history_restore(save, &oldest, NOW);
        fill_free_clusters();
        if (err != SAVE_HISTORY_OK && fault == CUT && cluster == SECTOR) {
            // FatFs adds a cluster to a directory before it clears it. New files in it can be out of reach then.
            CHECK(present == -2 ? read_number(game_path, save_size / 2 + 7) == 20 || is_aside() : read_number(game_path, save_size) == next);
            restore_card();
            turn_on();
            continue;
        }
        CHECK(err == SAVE_HISTORY_OK);
        CHECK(read_number(game_path, save_size) == wanted);
        after = read_copies();
        CHECK(read_copy(0) == wanted);
        if (present >= 0) {
            CHECK(after & (1ull << present));
            int index = 0;
            while (read_copy(index) != present) {
                index++;
            }
            save_copy_t undo = history.copies[index];
            CHECK(save_history_restore(save, &undo, NOW) == SAVE_HISTORY_OK);
            fill_free_clusters();
            CHECK(read_number(game_path, save_size) == present);
            CHECK(read_copies() == after);
        } else if (present == -2) {
            CHECK(is_aside());
        }
        restore_card();
        turn_on();
        if (!happened) {
            return;
        }
    }
}

/** The card has only a few free clusters. */
static void test_full_card (void) {
    write_contents(game_path, 20, save_size);
    uint64_t before = read_copies();
    save_copy_t oldest = history.copies[history.count - 1];
    int wanted = read_copy(history.count - 1);
    remember_card();
    if (card_sectors > 100000) {
        return;
    }
    for (UINT room = 0; room < save_size * 3; room += SECTOR * 3) {
        snprintf(situation, sizeof(situation), "full card, %u bytes free", room);
        CHECK(f_unlink("/noise") != FR_OK);
        FIL file;
        UINT done;
        memset(buffer, 0xEE, sizeof(buffer));
        CHECK(f_open(&file, "/noise", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
        while (f_write(&file, buffer, 128 * 1024, &done) == FR_OK && done == 128 * 1024) {}
        CHECK(f_lseek(&file, f_size(&file) > room ? f_size(&file) - room : 0) == FR_OK && f_truncate(&file) == FR_OK && f_close(&file) == FR_OK);

        bool kept = keep(NOW);
        CHECK(read_number(game_path, save_size) == 20);
        uint64_t after = read_copies();
        CHECK(kept ? (after & (1ull << 20)) != 0 : after == before);

        if (after & (1ull << wanted)) {
            save_history_err_t err = save_history_restore(save, &oldest, NOW);
            // Once there is a copy of the present save, putting back needs no room.
            CHECK(err == SAVE_HISTORY_OK || (!kept && err == SAVE_HISTORY_ERR_KEEP));
            CHECK(read_number(game_path, save_size) == (err == SAVE_HISTORY_OK ? wanted : 20));
            after = read_copies();
            CHECK(after & (1ull << wanted));
            CHECK(err != SAVE_HISTORY_OK || (after & (1ull << 20)));
        }
        restore_card();
        turn_on();
    }
}

/** A read error must never look like a missing file, because that is replaced by a new one. */
static void test_unreadable (void) {
    prepare(exfat ? FM_EXFAT : FM_FAT, 1, 8);
    remember_card();
    for (int step = 0;; step++) {
        snprintf(situation, sizeof(situation), "look for the save, step %d", step);
        set_fault(FAILED_READ, step);
        file_state_t state = safe_file_check(game_path, NULL, NULL);
        bool happened = fault_happened(FAILED_READ, step);
        clear_fault();
        CHECK(state != FILE_MISSING && (happened || state == FILE_FOUND));
        CHECK(read_number(game_path, save_size) == 1);
        if (!happened) {
            break;
        }
    }
}

/** Half an entry of another file in the folder of the saves. No call may stop the console. */
static void test_damaged_folder (void) {
    prepare(FM_EXFAT, 2, 8);
    save_history_list(save, &history);
    save_copy_t oldest = history.copies[1];
    int damaged = 0;
    for (int i = 0; i < card_sectors * SECTOR; i += 32) {
        if (card[i] == 0xC1 && memcmp(card + i + 2, "0\0""3\0", 4) == 0) {
            card[i] = 0;
            damaged++;
        }
    }
    CHECK(damaged == 1);
    turn_on();
    snprintf(situation, sizeof(situation), "damaged folder");
    CHECK(file_get_state(game_path, NULL) == FILE_ERROR && safe_file_check(game_path, NULL, NULL) == FILE_ERROR);
    CHECK(!file_is_missing(game_path) && !safe_file_open(game_path));
    CHECK(!keep(NOW));
    CHECK(save_history_restore(save, &oldest, NOW) == SAVE_HISTORY_ERR_KEEP);
    CHECK(save_history_list(save, &history) && history.count == 2);
}

static bool save_safely (const char *path, int number, size_t size) {
    make_contents(number, size);
    FILE *f = safe_file_open(path);
    if (!f) {
        return false;
    }
    fwrite(buffer, 1, size, f);
    return safe_file_commit(f, path);
}

/** The card stops for some commands, or for good, while a file is saved. Unlike after a cut, the menu goes on with what FatFs has in memory. */
static void test_outage (BYTE format) {
    static const char *path = "sd:/menu/config.ini", *other = "sd:/menu/history.ini";
    static const int lengths[] = { 1, 2, 5, 12, 40, 1000000 };
    size_t size = save_size + 100;
    prepare(format, 9, 3);
    CHECK(save_safely(path, 1, size) && save_safely(other, 2, size));
    write_contents(game_path, 20, save_size);
    remember_card();
    uint64_t copies = read_copies();
    copies &= ~(1ull << read_copy(history.count - 1));      // The oldest may go
    for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
        if (!in_share()) continue;
        for (int step = 0;; step++) {
            snprintf(situation, sizeof(situation), "outage of %d from %d, size %zu, cluster %d", lengths[i], step, size, cluster);
            turn_on();
            commands = 0;
            outage_start = step;
            outage_end = step + lengths[i];
            bool saved = save_safely(path, 3, size);
            bool kept = keep(NOW);
            bool saved_other = save_safely(other, 4, size);
            bool happened = commands > step;
            faults_tried++;
            if (i % 2 == 0) {
                // The card works again, and the menu saves once more.
                outage_start = -1;
                CHECK(file_get_state(path, NULL) != FILE_MISSING || file_get_state("sd:/menu/config.ini.tmp", NULL) == FILE_FOUND);
                CHECK(save_safely(path, 5, size) && read_number(path, size) == 5);
                saved = false;
            }
            turn_on();

            CHECK(safe_file_check(path, NULL, NULL) == FILE_FOUND && safe_file_check(other, NULL, NULL) == FILE_FOUND);
            fill_free_clusters();
            int number = read_number(path, size), other_number = read_number(other, size);
            CHECK(i % 2 == 0 ? number == 5 : saved ? number == 3 : number == 1 || number == 3);
            CHECK(saved_other ? other_number == 4 : other_number == 2 || other_number == 4);
            check_present(20);
            uint64_t after = read_copies();
            CHECK((after & copies) == copies && (!kept || (after & (1ull << 20))));
            CHECK(save_safely(path, 6, size) && read_number(path, size) == 6);
            restore_card();
            if (!happened) {
                break;
            }
        }
    }
    turn_on();
}

/* The background picture */

#define IN_USE      "sd:/menu/in_use"
#define PICTURES_FAT "/menu/backgrounds"
#define PICTURES    "sd:" PICTURES_FAT
#define NAME_FILE   "sd:/menu/name"
#define PICTURE     (5000)

/** 0 is no name. */
static bool save_name (void *number, bool is_new) {
    make_contents(is_new ? *(int *)number : 0, 10);
    FILE *f = safe_file_open(NAME_FILE);
    if (!f) {
        return false;
    }
    fwrite(buffer, 1, 10, f);
    return safe_file_commit(f, NAME_FILE);
}

/** Like background.c. */
static bool change_background (int number, bool keep) {
    if (!own_background_recover(IN_USE, PICTURES)) {
        return false;
    }
    char path[256];
    own_background_new_path(IN_USE, path);
    FILE *f = file_recreate(path) ? fopen(path, "wb") : NULL;
    if (!f) {
        return false;
    }
    setbuf(f, NULL);
    static const uint8_t blank[16];
    bool ok = fwrite(blank, sizeof(blank), 1, f) == 1;
    make_contents(number, PICTURE);
    ok = ok && fwrite(buffer + sizeof(blank), PICTURE - sizeof(blank), 1, f) == 1;
    ok = ok && fseek(f, 0, SEEK_SET) == 0 && fwrite(buffer, sizeof(blank), 1, f) == 1;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        file_delete(path);
        return false;
    }
    return own_background_swap(IN_USE, PICTURES, keep, save_name, &number);
}

/** Bits of the pictures in the folder. All of them have to be complete. */
static uint64_t read_pictures (void) {
    uint64_t found = 0;
    for (int i = 1; i <= 5; i++) {
        char path[256];
        get_path(PICTURES, i, path);
        int number = read_number(path, PICTURE);
        CHECK(number >= -1);
        found |= number < 0 ? 0 : 1ull << number;
    }
    return found;
}

/** What the user can do next: another picture, or delete one. Nothing else may be damaged by it. */
static void check_background (bool keep, int before, bool is_new) {
    int in_use = read_number(IN_USE, PICTURE);
    CHECK(in_use == before || in_use == 21);
    CHECK(!is_new || in_use == 21);
    uint64_t pictures = read_pictures();
    CHECK(!keep || before != 20 || in_use == 20 || pictures & (1ull << 20));
    CHECK(in_use != 20 || pictures == 0);
    CHECK(file_get_state(IN_USE ".tmp", NULL) == FILE_MISSING);
    // With the wrong name, the menu could delete a picture that is nowhere else.
    safe_file_recover(NAME_FILE);
    int name = read_number(NAME_FILE, 10);
    CHECK(name == 0 || name == in_use);
    // Nothing may be in clusters that count as free, or belong to two files.
    fill_first_clusters(2);
    CHECK(read_number(IN_USE, PICTURE) == in_use && read_pictures() == pictures);
}

static void check_deleting (void) {
    int in_use = read_number(IN_USE, PICTURE);
    char path[256];
    get_path(PICTURES, 1, path);
    file_delete(path);
    fill_first_clusters(2);
    CHECK(read_number(IN_USE, PICTURE) == in_use);
}

/** A change, or without a number the move alone, as for "None". */
static bool change_or_move (int number, bool keep) {
    if (number) {
        return change_background(number, keep);
    }
    return own_background_recover(IN_USE, PICTURES) && own_background_move(IN_USE, PICTURES);
}

/** One start of the menu with a fault, and one without. Returns whether there was a fault. */
static bool recover_with (int fault, int step) {
    set_fault(fault, step);
    own_background_recover(IN_USE, PICTURES);
    bool happened = fault_happened(fault, step);
    clear_fault();
    CHECK(own_background_recover(IN_USE, PICTURES));
    return happened;
}

static void test_background (int fault) {
    static const struct { int number; bool keep; int before; } rounds[] = {
        { 21, false, 20 }, { 21, true, 20 }, { 21, true, -1 }, { 0, true, 20 },
    };
    for (int round = 0; round < 4; round++) {
        int number = rounds[round].number, before = rounds[round].before;
        bool keep = rounds[round].keep;
        int name = before == 20 && !keep ? 20 : 0;
        if (before == 20) {
            write_contents(IN_USE, 20, PICTURE);
        }
        save_name(&name, true);
        remember_card();
        bool more = true;
        for (int step = 0; more; step++) {
            // At the next start there is another fault, at each of its steps.
            for (int next_fault = 0; more && next_fault < FAULTS; next_fault++) {
                bool again = true;
                for (int next = 0; more && again; next++) {
                    snprintf(situation, sizeof(situation), "background, round %d, fault %d, step %d, then fault %d, step %d",
                        round, fault, step, next_fault, next);
                    set_fault(fault, step);
                    bool ok = change_or_move(number, keep);
                    more = fault_happened(fault, step);
                    clear_fault();
                    CHECK(more || ok);
                    again = recover_with(next_fault, next);
                    if (number) {
                        check_background(keep, before, ok);
                        check_deleting();
                        CHECK(change_background(22, true) && read_number(IN_USE, PICTURE) == 22);
                    } else {
                        int in_use = read_number(IN_USE, PICTURE);
                        uint64_t pictures = read_pictures();
                        CHECK(in_use == 20 ? pictures == 0 : in_use == -1 && pictures == 1ull << 20);
                        CHECK(!ok || in_use == -1);
                        fill_first_clusters(2);
                        CHECK(read_number(IN_USE, PICTURE) == in_use && read_pictures() == pictures);
                    }
                    restore_card();
                    turn_on();
                }
            }
        }
        // The next round starts without the pictures of this one.
        file_delete(IN_USE);
        remember_card();
    }
}

/** A PC can mark a picture as read-only. That doesn't stop a change, unless it is a second name for the one in use. */
static void test_read_only (void) {
    write_contents(IN_USE, 20, PICTURE);
    CHECK(change_background(21, true));
    CHECK(f_chmod(PICTURES_FAT "/Your own.background", AM_RDO, AM_RDO) == FR_OK);
    CHECK(change_background(22, true) && read_number(IN_USE, PICTURE) == 22);
    CHECK(read_pictures() == (1ull << 20 | 1ull << 21));
}

int main (void) {
    static game_save_t game = { .game = "NSGE-00-0123456789ABCDEF" };
    save = &game;
    save_history_init("sd:/");

    // Names of 10, 20 and 40 letters. On exFAT the entries of the first and the last cross the ends of sectors.
    static const char *names[] = { "Mario1.sav", "Super Game (USA).sav", "Legend of a Long Name, The (Europe).sav" };
    static const struct { BYTE format; int sectors; int cluster; size_t size; int stride; } cards[] = {
        { FM_FAT32, 72000, 512, 512, 1 }, { FM_FAT, 12000, 4096, 2048, 1 }, { FM_FAT, 12000, 4096, 32 * 1024, 7 },
        { FM_EXFAT, 12000, 4096, 2048, 1 }, { FM_EXFAT, 12000, 4096, 32 * 1024, 7 }, { FM_EXFAT, 12000, 512, 2048, 1 },
        { FM_FAT32, 540000, 4096, 128 * 1024, 101 },
    };
    CHECK(!getenv("CARD") || atoi(getenv("CARD")) < (int)(sizeof(cards) / sizeof(cards[0])));
    for (size_t i = 0; i < sizeof(cards) / sizeof(cards[0]); i++) {
        // CARD=2 runs only that card.
        if (getenv("CARD") && atoi(getenv("CARD")) != (int)i) continue;
        BYTE format = cards[i].format;
        exfat = format == FM_EXFAT;
        card_sectors = cards[i].sectors;
        cluster = cards[i].cluster;
        save_size = game.size = cards[i].size;
        stride = cards[i].stride;
        for (int n = 0; n < 3; n++) {
            game_name = names[n];
            snprintf(game_path, sizeof(game_path), "sd:/games/%s", game_name);
            CHECK(save_history_set_path(&game, game_path));
            for (int fault = 0; fault < FAULTS; fault++) {
                if (n == 1 && in_share()) {
                    prepare(format, 9, 0);
                    test_keep(fault);
                }
                // The name of the save and of its replacement can be in two sectors of the directory.
                int positions = fault == CUT && save_size <= 2048 ? 16 : 1;
                for (int fillers = 0; fillers < positions; fillers += n == 1 ? 1 : 5) {
                    stop_twice = n == 1 && fillers == 0;
                    for (int present = -2; present < 1; present++) {
                        if (!in_share()) continue;
                        prepare(format, 9, fillers);
                        test_restore(fault, present == 0 ? 20 : present);
                    }
                }
            }
            if (exfat && cluster > SECTOR && in_share()) {
                test_unreadable();
                test_damaged_folder();
            }
        }
        for (int fault = 0; fault < FAULTS; fault++) {
            prepare(format, 0, 0);
            test_background(fault);
        }
        prepare(format, 0, 0);
        test_read_only();
        if (stride == 1) {
            test_outage(format);
        }
        if (in_share()) {
            prepare(format, 9, 0);
            test_full_card();
        }
    }
    printf("%d folders damaged by a cut without a save to replace\n", damaged_folders);
    printf("%d put-backs stopped halfway, and then once more\n", stopped);
    printf("%d faults\n", faults_tried);
    return 0;
}
