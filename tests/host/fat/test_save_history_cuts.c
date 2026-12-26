// Runs the save history on FatFs itself, on a card in memory. Power goes off after every single sector that is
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
#define CARD_SECTORS    (72000)
#define NOW             (1782655380)    // 2026-06-28 14:03 UTC
#define GAME            "sd:/games/Super Game (USA).sav"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #x, situation); exit(1); } } while (0)

static char situation[128];

/* The card */

static int card_sectors;
static uint8_t card[CARD_SECTORS * SECTOR];
static uint8_t original[CARD_SECTORS * SECTOR];
static bool changed[CARD_SECTORS];
static int writes, reads;
static int writes_until_cut = -1;   // then nothing works any more
static int fail_write = -1, fail_read = -1;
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

DRESULT disk_read (BYTE drive, BYTE *buffer, LBA_t sector, UINT count) {
    if (!power || reads++ == fail_read) {
        return RES_ERROR;
    }
    CHECK(sector + count <= (LBA_t)card_sectors);
    memcpy(buffer, card + sector * SECTOR, count * SECTOR);
    return RES_OK;
}

DRESULT disk_write (BYTE drive, const BYTE *buffer, LBA_t sector, UINT count) {
    CHECK(sector + count <= (LBA_t)card_sectors);
    for (UINT i = 0; i < count; i++) {
        if (!power || writes == writes_until_cut) {
            power = false;
            return RES_ERROR;
        }
        if (writes++ == fail_write) {
            return RES_ERROR;
        }
        memcpy(card + (sector + i) * SECTOR, buffer + i * SECTOR, SECTOR);
        changed[sector + i] = true;
    }
    return RES_OK;
}

static void remember_card (void) {
    memcpy(original, card, sizeof(card));
    memset(changed, 0, sizeof(changed));
}

static void restore_card (void) {
    for (int i = 0; i < card_sectors; i++) {
        if (changed[i]) {
            memcpy(card + i * SECTOR, original + i * SECTOR, SECTOR);
            changed[i] = false;
        }
    }
}

static FATFS fs;

static void turn_on (void) {
    power = true;
    writes = reads = 0;
    writes_until_cut = fail_write = fail_read = -1;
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
    return fopencookie(file, flags & FA_READ ? "rb" : "wb", (cookie_io_functions_t) { cookie_read, cookie_write, NULL, cookie_close });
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

#include "menu/path.c"
#include "utils/fs.c"
#include "utils/safe_file.c"
#include "menu/save_history.c"

/* The tests */

static size_t save_size;
static int cluster;
static int stride;     // Most sectors of a large save are the same case
static uint8_t buffer[128 * 1024 + 1];
static const game_save_t *save;
static save_history_t history;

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
    FILE *f = fopen(path, "rb");
    if (!f) {
        return -1;
    }
    size_t length = fread(actual, 1, sizeof(actual), f);
    fclose(f);
    make_contents(actual[0], size);
    return length == size && actual[0] < 64 && memcmp(buffer, actual, size) == 0 ? actual[0] : -2;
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
static void fill_free_clusters (void) {
    FIL file;
    UINT done;
    memset(buffer, 0xEE, sizeof(buffer));
    CHECK(f_open(&file, "/noise", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
    FRESULT result;
    while ((result = f_write(&file, buffer, 128 * 1024, &done)) == FR_OK && done == 128 * 1024) {}
    CHECK(result == FR_OK && f_close(&file) == FR_OK);
    CHECK(f_unlink("/noise") == FR_OK);
}

static void prepare (BYTE format, int copies, int fillers) {
    static uint8_t work[64 * 1024];
    MKFS_PARM options = { .fmt = format | FM_SFD, .au_size = cluster, .n_fat = 2 };
    memset(card, 0, sizeof(card));
    CHECK(f_mount(&fs, "", 0) == FR_OK);
    CHECK(f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    turn_on();
    CHECK(f_mkdir("/games") == FR_OK && f_mkdir("/menu") == FR_OK);
    // Moves the entry of the save through the sectors of its directory.
    for (int i = 0; i < fillers; i++) {
        char path[40];
        // On exFAT FatFs can't read a directory with half of an entry, so none may cross the end of a sector.
        snprintf(path, sizeof(path), "sd:/games/Another Game %02d.z64", i);
        write_contents(path, 0, 1);
    }
    for (int i = 1; i <= copies; i++) {
        write_contents(GAME, i, save_size);
        CHECK(save_history_keep(save, NOW + i * 60));
        CHECK(read_copies() & (1ull << i));
    }
}

/** What a start does. The contents before were `old`, `also` is allowed too. */
static void check_present (int old, int also) {
    safe_file_recover(GAME);
    int number = read_number(GAME, save_size);
    CHECK(number == old || number == also);
}

/** The save that was cut short has another name. A power cut can leave an empty file with the first one. */
static bool is_aside (void) {
    return read_number(GAME ".bak", save_size / 2 + 7) == 20 || read_number(GAME ".bak2", save_size / 2 + 7) == 20;
}

enum { CUT, FAILED_WRITE, FAILED_READ, FAULTS };

static void set_fault (int fault, int step) {
    int *when[] = { &writes_until_cut, &fail_write, &fail_read };
    writes = reads = 0;
    *when[fault] = step;
}

static bool fault_happened (int fault, int step) {
    return fault == FAILED_READ ? reads > step : writes > step || !power;
}

static void clear_fault (void) {
    turn_on();
}

/** A new save, with 8 copies already there. */
static int test_keep (int fault) {
    write_contents(GAME, 20, save_size);
    uint64_t before = read_copies();
    CHECK(history.count == SAVE_HISTORY_COPIES);
    uint64_t oldest = 1ull << read_copy(history.count - 1);
    remember_card();
    for (int step = 0;; step += stride) {
        snprintf(situation, sizeof(situation), "keep, size %zu, fault %d, step %d", save_size, fault, step);
        set_fault(fault, step);
        bool ok = save_history_keep(save, NOW);
        bool happened = fault_happened(fault, step);
        clear_fault();

        check_present(20, 20);
        uint64_t after = read_copies();
        // The oldest only goes when the new one is there.
        CHECK((after & (before & ~oldest)) == (before & ~oldest));
        CHECK((after & oldest) || (after & (1ull << 20)));
        CHECK(!ok || (after & (1ull << 20)));

        // The next start, and other files that are written after it.
        CHECK(save_history_keep(save, NOW));
        fill_free_clusters();
        after = read_copies();
        CHECK((after & (1ull << 20)) && history.count >= SAVE_HISTORY_COPIES && history.count <= SAVE_HISTORY_COPIES + 1);
        check_present(20, 20);
        // One more puts the number of copies right.
        write_contents(GAME, 21, save_size);
        CHECK(save_history_keep(save, NOW));
        after = read_copies();
        CHECK(history.count == SAVE_HISTORY_COPIES && read_copy(0) == 21 && read_copy(1) == 20);
        restore_card();
        turn_on();
        if (!happened) {
            return step;
        }
    }
}

/** Put the oldest copy back, while the present save has no copy yet. `present` is -2 for one that was cut short. */
static int test_restore (int fault, int present) {
    if (present == -2) {
        write_contents(GAME, 20, save_size / 2 + 7);
    } else {
        write_contents(GAME, present, save_size);
    }
    uint64_t before = read_copies();
    save_copy_t oldest = history.copies[history.count - 1];
    int wanted = read_copy(history.count - 1);
    int second = read_copy(history.count - 2);
    remember_card();
    for (int step = 0;; step += stride) {
        snprintf(situation, sizeof(situation), "restore, size %zu, present %d, fault %d, step %d", save_size, present, fault, step);
        set_fault(fault, step);
        save_history_err_t err = save_history_restore(save, &oldest, NOW);
        bool happened = fault_happened(fault, step);
        clear_fault();

        check_present(present, wanted);
        int number = read_number(GAME, save_size);
        uint64_t after = read_copies();
        CHECK((after | (1ull << second)) == ((present < 0 ? 0 : after & (1ull << present)) | before));
        CHECK(after & (1ull << wanted));
        CHECK(happened || err == SAVE_HISTORY_OK);
        if (err == SAVE_HISTORY_OK) {
            CHECK(number == wanted);
        }
        if (number == wanted && present >= 0) {
            CHECK(after & (1ull << present));
        }
        if (present == -2) {
            CHECK(read_number(GAME, save_size / 2 + 7) == 20 || is_aside());
        }

        // Do it again, and then undo it.
        err = save_history_restore(save, &oldest, NOW);
        fill_free_clusters();
        if (err != SAVE_HISTORY_OK && fault == CUT && cluster == SECTOR) {
            // FatFs adds a cluster to a directory before it clears it. New files in it can be out of reach then.
            CHECK(present == -2 ? read_number(GAME, save_size / 2 + 7) == 20 : number == present && read_number(GAME, save_size) == present);
            restore_card();
            turn_on();
            continue;
        }
        CHECK(err == SAVE_HISTORY_OK);
        CHECK(read_number(GAME, save_size) == wanted);
        after = read_copies();
        CHECK(after & (1ull << wanted));
        if (present >= 0) {
            CHECK(after & (1ull << present));
            int index = 0;
            while (read_copy(index) != present) {
                index++;
            }
            save_copy_t undo = history.copies[index];
            CHECK(save_history_restore(save, &undo, NOW) == SAVE_HISTORY_OK);
            fill_free_clusters();
            CHECK(read_number(GAME, save_size) == present);
            CHECK(read_copies() == after);
        } else {
            CHECK(is_aside());
        }
        restore_card();
        turn_on();
        if (!happened) {
            return step;
        }
    }
}

/** The card has only a few free clusters. */
static void test_full_card (void) {
    write_contents(GAME, 20, save_size);
    uint64_t before = read_copies();
    save_copy_t oldest = history.copies[history.count - 1];
    int wanted = read_copy(history.count - 1);
    remember_card();
    for (UINT room = 0; room < save_size * 3; room += SECTOR * 3) {
        snprintf(situation, sizeof(situation), "full card, %u bytes free", room);
        CHECK(f_unlink("/noise") != FR_OK);
        FIL file;
        UINT done;
        memset(buffer, 0xEE, sizeof(buffer));
        CHECK(f_open(&file, "/noise", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
        while (f_write(&file, buffer, 128 * 1024, &done) == FR_OK && done == 128 * 1024) {}
        CHECK(f_lseek(&file, f_size(&file) > room ? f_size(&file) - room : 0) == FR_OK && f_truncate(&file) == FR_OK && f_close(&file) == FR_OK);

        bool kept = save_history_keep(save, NOW);
        CHECK(read_number(GAME, save_size) == 20);
        uint64_t after = read_copies();
        CHECK(kept ? (after & (1ull << 20)) != 0 : after == before);

        if (after & (1ull << wanted)) {
            save_history_err_t err = save_history_restore(save, &oldest, NOW);
            CHECK(read_number(GAME, save_size) == (err == SAVE_HISTORY_OK ? wanted : 20));
            after = read_copies();
            CHECK(after & (1ull << wanted));
            CHECK(err != SAVE_HISTORY_OK || (after & (1ull << 20)));
        }
        restore_card();
        turn_on();
    }
}

int main (void) {
    static game_save_t game = { .game = "NSGE-00-0123456789ABCDEF" };
    save = &game;
    save_history_init("sd:/");
    CHECK(save_history_set_path(&game, GAME));

    static const struct { BYTE format; int sectors; int cluster; size_t size; } cards[] = {
        { FM_FAT32, 72000, 512, 512 }, { FM_FAT, 12000, 4096, 2048 }, { FM_FAT, 12000, 4096, 32 * 1024 },
        { FM_EXFAT, 12000, 4096, 2048 }, { FM_EXFAT, 12000, 4096, 32 * 1024 },
    };
    int steps = 0;
    for (size_t i = 0; i < sizeof(cards) / sizeof(cards[0]); i++) {
        // CARD=2 runs only that card.
        if (getenv("CARD") && atoi(getenv("CARD")) != (int)i) continue;
        fprintf(stderr, "card %zu\n", i);
        BYTE format = cards[i].format;
        card_sectors = cards[i].sectors;
        cluster = cards[i].cluster;
        save_size = game.size = cards[i].size;
        stride = save_size > 2048 ? 7 : 1;
        for (int fault = 0; fault < FAULTS; fault++) {
            prepare(format, 9, 0);
            steps += test_keep(fault);
            // The name of the save and of its replacement can be in two sectors of the directory.
            int positions = fault == CUT && save_size <= 2048 ? 16 : 1;
            for (int fillers = 0; fillers < positions; fillers++) {
                prepare(format, 9, fillers);
                steps += test_restore(fault, 20);
                prepare(format, 9, fillers);
                steps += test_restore(fault, -2);
            }
        }
        prepare(format, 9, 0);
        test_full_card();
    }
    printf("%d faults\n", steps);
    return 0;
}
