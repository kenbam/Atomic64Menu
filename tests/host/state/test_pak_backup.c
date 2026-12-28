#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "change_from_menu.h"
#include "host.h"
#include "libdragon.h"
#include "load_pak.h"
#include "menu/pak_backup.h"
#include "menu/pak_banks.h"
#include "menu/rom_info.h"
#include "menu/virtual_pak.h"
#include "put_note.h"
#include "sim_pak.h"
#include "utils/fs.h"

#define NOW     (1782655380)    // 2026-06-28 14:03 UTC

static uint8_t before[4 * BANK];
static uint8_t header[PAK_HEADER_PAGES(4) * PAK_PAGE_SIZE];
static char path[PAK_BACKUP_PATH_LENGTH];
static pak_contents_t contents;

bool rom_info_get_stable_id (const rom_info_t *rom_info, char *out, size_t out_len) { return false; }
bool rom_info_get_stable_id_for_path (const char *path, char *out, size_t out_len) { return false; }

static void add_save (int port, char letter, int pages) {
    uint8_t note[PAK_NOTE_HEADER_SIZE + (50 * PAK_PAGE_SIZE)];
    memset(note, letter, sizeof(note));
    CHECK(pak_note_header_parse("NFZE.01-MARIO KART 64", note));
    note[16] = 0x1A + (letter - 'A');
    CHECK(put_note(sim[port].data, note, PAK_NOTE_HEADER_SIZE + (pages * PAK_PAGE_SIZE)));
}

static void insert_with_saves (int port, int banks, int saves) {
    uint8_t serial[24];
    pak_new_serial(serial);
    sim_insert(port, banks);
    pak_image_format(sim[port].data, banks, serial);
    for (int i = 0; i < saves; i++) {
        add_save(port, 'A' + i, 10);
    }
    memcpy(before, sim[port].data, sizeof(before));
    memcpy(header, sim[port].data, sizeof(header));
}

static bool file_has (const char *name, const void *data, size_t size) {
    FILE *f = fopen(name, "rb");
    if (!f) {
        return false;
    }
    static uint8_t buffer[(4 * BANK) + 1];
    bool same = fread(buffer, 1, sizeof(buffer), f) == size && memcmp(buffer, data, size) == 0;
    fclose(f);
    return same;
}

static bool pak_is_unchanged (void) {
    return memcmp(before, sim[0].data, sim[0].banks * BANK) == 0;
}

static int find_commands (int at_least) {
    int start = sim_commands;
    open_pak_t pak;
    CHECK(open_pak_find(&pak, 0, at_least) == PAK_OK);
    open_pak_close(&pak);
    return sim_commands - start;
}

static int count_backups (void) {
    int count = 0;
    directory_t dir;
    for (directory_result_t r = directory_first(&dir, "./menu/pak_backups"); r == DIRECTORY_MORE; r = directory_next(&dir)) {
        count += strstr(dir.name, ".pak") != NULL;
    }
    return count;
}

static void remove_pak (void) { sim[0].type = JOYPAD_ACCESSORY_TYPE_NONE; }

static void test_backup (void) {
    sim_reset();
    insert_with_saves(0, 1, 3);
    CHECK(pak_backup_create(0, NOW, path, NULL) == PAK_OK && file_has(path, before, BANK));
    CHECK(strcmp(path, "./menu/pak_backups/Pak 2026-06-28 14.03 AARIO KART 64 +2.pak") == 0);
    // The same minute, and the same saves on another pak.
    CHECK(pak_backup_create(0, NOW, path, NULL) == PAK_OK && file_has(path, before, BANK));
    CHECK(strcmp(path, "./menu/pak_backups/Pak 2026-06-28 14.03 AARIO KART 64 +2 (2).pak") == 0);
    // The clock was never set.
    CHECK(pak_backup_create(0, 0, path, NULL) == PAK_OK && strcmp(path, "./menu/pak_backups/Pak AARIO KART 64 +2.pak") == 0);

    insert_with_saves(0, 4, 1);
    CHECK(pak_backup_create(0, NOW, path, NULL) == PAK_OK && file_has(path, before, 4 * BANK));

    // A name with characters that FAT doesn't allow.
    sim_reset();
    insert_with_saves(0, 1, 0);
    uint8_t note[PAK_NOTE_HEADER_SIZE + PAK_PAGE_SIZE] = {0};
    CHECK(pak_note_header_parse("NFZE.01-A:B?/C*\".D", note));
    CHECK(put_note(sim[0].data, note, sizeof(note)));
    memcpy(header, sim[0].data, sizeof(header));
    CHECK(pak_backup_note(0, header, 0, NOW, path, NULL) == PAK_OK);
    CHECK(strcmp(path, "./menu/pak_backups/notes/Save 2026-06-28 14.03 ABC.D.paknote") == 0);
    uint8_t *loaded;
    size_t size;
    CHECK(pak_note_file_load(path, &loaded, &size) == PAK_OK && size == sizeof(note) && memcmp(loaded, note, size) == 0);
    free(loaded);

    // The card is full.
    CHECK(pak_backup_new_path(NULL, NULL, 1, path));
    fill_card("./menu/pak_backups/Pak.pak");
    sim_reset();
    insert_with_saves(0, 1, 0);
    CHECK(pak_backup_create(0, 0, path, NULL) == PAK_ERR_FILE_WRITE && path[0] == '\0');
    CHECK(file_is_missing("./menu/pak_backups/Pak.pak") && file_is_missing("./menu/pak_backups/Pak.pak.tmp"));

    // The pak is pulled out.
    sim_action = remove_pak;
    sim_action_at = 700;
    CHECK(pak_backup_create(0, 0, path, NULL) == PAK_ERR_MISSING && file_is_missing("./menu/pak_backups/Pak.pak"));
}

static void test_files (void) {
    uint8_t *data;
    int banks;
    size_t size;
    sim_reset();
    insert_with_saves(0, 1, 2);
    CHECK(pak_file_save("good.pak", sim[0].data, BANK) == PAK_OK);
    CHECK(load_pak("good.pak", &data, &banks) == PAK_OK && banks == 1 && memcmp(data, sim[0].data, BANK) == 0);
    free(data);

    // An emulator stores four paks in one file.
    static uint8_t four[4 * BANK];
    memset(four, 0xFF, sizeof(four));
    memcpy(four, sim[0].data, BANK);
    CHECK(pak_file_save("four.mpk", four, sizeof(four)) == PAK_OK);
    CHECK(load_pak("four.mpk", &data, &banks) == PAK_OK && banks == 1);
    free(data);

    // Cut short, garbage, empty, missing, unreadable.
    CHECK(pak_file_save("short.pak", sim[0].data, BANK - 1) == PAK_OK);
    CHECK(load_pak("short.pak", &data, &banks) == PAK_ERR_FILE_DAMAGED && !data);
    memset(four, 0x5A, sizeof(four));
    CHECK(pak_file_save("garbage.pak", four, BANK) == PAK_OK);
    CHECK(load_pak("garbage.pak", &data, &banks) == PAK_ERR_FILE_DAMAGED && !data);
    write_file("empty.pak", "");
    CHECK(load_pak("empty.pak", &data, &banks) == PAK_ERR_FILE_DAMAGED);
    CHECK(load_pak("missing.pak", &data, &banks) == PAK_ERR_FILE_READ);
    break_file("broken.pak");
    CHECK(load_pak("broken.pak", &data, &banks) == PAK_ERR_FILE_READ);
    // Power was lost just before the new file got its name.
    CHECK(rename("good.pak", "good.pak.tmp") == 0);
    CHECK(load_pak("good.pak", &data, &banks) == PAK_OK);
    free(data);

    // A file of an older version, and the same with a name that doesn't say what it is.
    static uint8_t pages[3 * PAK_PAGE_SIZE];
    memset(pages, 0x42, sizeof(pages));
    CHECK(pak_file_save("NFZE.01-MARIO KART 64.A_2025-01-01_10-00-00.paknote", pages, sizeof(pages)) == PAK_OK);
    CHECK(pak_note_file_load("NFZE.01-MARIO KART 64.A_2025-01-01_10-00-00.paknote", &data, &size) == PAK_OK);
    CHECK(size == sizeof(pages) + PAK_NOTE_HEADER_SIZE && memcmp(data + PAK_NOTE_HEADER_SIZE, pages, sizeof(pages)) == 0);
    pak_note_t note;
    pak_note_header_describe(data, &note);
    CHECK(strcmp(note.name, "MARIO KART 64.A") == 0);
    free(data);
    CHECK(pak_file_save("my save.paknote", pages, sizeof(pages)) == PAK_OK);
    CHECK(pak_note_file_load("my save.paknote", &data, &size) == PAK_ERR_FILE_DAMAGED && !data);
}

static void test_changes (void) {
    // Deleting: a backup first, and only the one save goes.
    sim_reset();
    insert_with_saves(0, 1, 3);
    pak_change_t change = { .type = PAK_CHANGE_DELETE_NOTE, .index = 1, .header = header, .reason = "before delete" };
    CHECK(pak_change_apply(0, &change, NOW, path, NULL) == PAK_OK && file_has(path, before, BANK));
    CHECK(pak_image_list(sim[0].data, &contents) && contents.count == 2);
    size_t data_start = PAK_HEADER_PAGES(1) * PAK_PAGE_SIZE;
    CHECK(memcmp(sim[0].data + data_start, before + data_start, BANK - data_start) == 0);

    // The screen shows another pak than the one that is in now.
    static uint8_t old_header[sizeof(header)];
    memcpy(old_header, header, sizeof(header));
    insert_with_saves(0, 1, 3);
    change.header = old_header;
    int backups = count_backups();
    CHECK(pak_change_apply(0, &change, NOW, path, NULL) == PAK_ERR_CHANGED && pak_is_unchanged() && count_backups() == backups);

    // Erasing. The card is full: nothing happens.
    change = (pak_change_t) { .type = PAK_CHANGE_ERASE, .header = header, .reason = "before erase" };
    fill_card("./menu/pak_backups/Pak AARIO KART 64 +2 before erase.pak");
    CHECK(pak_change_apply(0, &change, 0, path, NULL) == PAK_ERR_FILE_WRITE && pak_is_unchanged());
    CHECK(pak_change_apply(0, &change, 0, path, NULL) == PAK_OK && file_has(path, before, BANK));
    CHECK(pak_image_list(sim[0].data, &contents) && contents.count == 0);
    // An empty pak needs no backup.
    memcpy(header, sim[0].data, sizeof(header));
    backups = count_backups();
    CHECK(pak_change_apply(0, &change, 0, path, NULL) == PAK_OK && path[0] == '\0' && count_backups() == backups);

    // A broken 4 bank pak is erased as a whole and backed up first.
    sim_insert(0, 4);
    memcpy(before, sim[0].data, sizeof(before));
    memcpy(header, sim[0].data, sizeof(header));
    CHECK(pak_change_apply(0, &change, NOW, path, NULL) == PAK_OK && file_has(path, before, 4 * BANK));
    CHECK(pak_image_list(sim[0].data, &contents) && contents.banks == 4 && contents.count == 0);
    for (int i = PAK_HEADER_PAGES(4) * PAK_PAGE_SIZE; i < 4 * BANK; i++) {
        CHECK(sim[0].data[i] == 0);
    }

    // A backup of 4 banks doesn't fit on a small pak.
    static uint8_t data[4 * BANK];
    memcpy(data, sim[0].data, sizeof(data));
    insert_with_saves(0, 1, 2);
    CHECK(pak_file_save("restore.pak", data, sizeof(data)) == PAK_OK);
    change = (pak_change_t) { .type = PAK_CHANGE_REPLACE, .path = "restore.pak", .banks = 4, .header = header, .reason = "before restore" };
    CHECK(pak_change_apply(0, &change, NOW, path, NULL) == PAK_ERR_TOO_SMALL && pak_is_unchanged());

    // A small one on a pak with 4 banks. All of what was there is in the backup.
    insert_with_saves(0, 1, 2);
    memcpy(data, sim[0].data, BANK);
    CHECK(pak_file_save("restore.pak", data, BANK) == PAK_OK);
    insert_with_saves(0, 4, 3);
    change.banks = 1;
    CHECK(pak_change_apply(0, &change, NOW, path, NULL) == PAK_OK && file_has(path, before, 4 * BANK));
    CHECK(memcmp(sim[0].data, data, BANK) == 0 && memcmp(sim[0].data + BANK, before + BANK, 3 * BANK) == 0);

    // The pak is pulled out at any time: the backup is complete or the pak is unchanged.
    for (int at = 0; at < 3200; at += 97) {
        insert_with_saves(0, 1, 3);
        change.header = header;
        sim_action = remove_pak;
        sim_action_at = at;
        pak_err_t err = pak_change_apply(0, &change, NOW, path, NULL);
        CHECK(err == PAK_OK || err == PAK_ERR_MISSING);
        CHECK(pak_is_unchanged() || file_has(path, before, BANK));
    }
    sim_action_at = -1;

    // Adding a save, until there is no room.
    insert_with_saves(0, 1, 0);
    static uint8_t note[PAK_NOTE_HEADER_SIZE + (100 * PAK_PAGE_SIZE)];
    CHECK(pak_note_header_parse("NFZE.01-ONE", note));
    change = (pak_change_t) { .type = PAK_CHANGE_ADD_NOTE, .data = note, .size = sizeof(note), .reason = "before change" };
    CHECK(change_from_menu(0, &change, NOW, path, NULL) == PAK_OK);
    CHECK(pak_note_header_parse("NFZE.01-TWO", note));
    memcpy(before, sim[0].data, sizeof(before));
    CHECK(change_from_menu(0, &change, NOW, path, NULL) == PAK_ERR_NO_ROOM && pak_is_unchanged());
}

/** Saves of an older version can end within a page. The others on the pak stay as they are. */
static void test_add_save (void) {
    for (int banks = 1; banks <= 4; banks += 3) {
        sim_reset();
        insert_with_saves(0, banks, 3);
        static uint8_t note[PAK_NOTE_HEADER_SIZE + (30 * PAK_PAGE_SIZE) + 100];
        for (size_t i = 0; i < sizeof(note); i++) {
            note[i] = rand();
        }
        CHECK(pak_note_header_parse("NFZE.01-NEW", note));
        pak_change_t change = { .type = PAK_CHANGE_ADD_NOTE, .data = note, .size = sizeof(note), .reason = "before change" };
        CHECK(change_from_menu(0, &change, NOW, path, NULL) == PAK_OK && file_has(path, before, banks * BANK));
        CHECK(pak_image_list(sim[0].data, &contents) && contents.count == 4 && contents.notes[3].pages == 31);
        for (int i = 0; i < 4; i++) {
            size_t size, old_size;
            uint8_t *is = extract_note(sim[0].data, i, &size);
            uint8_t *was = i < 3 ? extract_note(before, i, &old_size) : NULL;
            CHECK(is && (was ? size == old_size && memcmp(is, was, size) == 0 : memcmp(is, note, sizeof(note)) == 0));
            for (size_t n = sizeof(note); i == 3 && n < size; n++) {
                CHECK(is[n] == 0);
            }
            free(is);
            free(was);
        }
    }
}

// Part of the address sanitizer, but its header is missing on some systems
int __sanitizer_install_malloc_and_free_hooks (void (*on_malloc) (const volatile void *, size_t), void (*on_free) (const volatile void *));

static size_t largest;

static void note_size (const volatile void *data, size_t size) { largest = size > largest ? size : largest; }
static void note_free (const volatile void *data) {}

static void clear_backups (void) { CHECK(system("rm -rf ./menu/pak_backups && mkdir -p ./menu/pak_backups") == 0); }

static int malloc_fails_at;     // The nth time from now, 0 for never

void *__real_malloc (size_t size);
void *__real_calloc (size_t count, size_t size);
static bool malloc_fails (void) { return malloc_fails_at > 0 && --malloc_fails_at == 0; }
void *__wrap_malloc (size_t size) { return malloc_fails() ? NULL : __real_malloc(size); }
void *__wrap_calloc (size_t count, size_t size) { return malloc_fails() ? NULL : __real_calloc(count, size); }

/** Without enough memory, no save is called damaged, no room is asked for, and nothing changes. */
static void test_no_memory (int banks) {
    static uint8_t note[PAK_NOTE_HEADER_SIZE + (30 * PAK_PAGE_SIZE)];
    CHECK(pak_note_header_parse("NFZE.01-NEW", note));
    insert_with_saves(0, banks, 3);
    CHECK(pak_file_save("restore.pak", before, banks * BANK) == PAK_OK);
    const pak_change_t changes[] = {
        { .type = PAK_CHANGE_DELETE_NOTE, .index = 1, .reason = "before delete" },
        { .type = PAK_CHANGE_ADD_NOTE, .data = note, .size = sizeof(note), .reason = "before change" },
        { .type = PAK_CHANGE_ERASE, .reason = "before erase" },
        { .type = PAK_CHANGE_REPLACE, .path = "restore.pak", .banks = banks, .reason = "before restore" },
    };
    for (int i = 0; i < 5; i++) {
        for (int at = 1;; at++) {
            clear_backups();
            insert_with_saves(0, banks, 3);
            memcpy(header, sim[0].data, sizeof(header));
            malloc_fails_at = at;
            pak_err_t err = i < 4 ? change_from_menu(0, &changes[i], 0, path, NULL) : pak_backup_note(0, header, 1, 0, path, NULL);
            bool failed = malloc_fails_at == 0;
            malloc_fails_at = 0;
            if (!failed) {
                CHECK(err == PAK_OK && at > 3);
                break;
            }
            // A copy of a path takes memory too. Without that, the card can't be written.
            CHECK(err == PAK_OK || ((err == PAK_ERR_MEMORY || err == PAK_ERR_FILE_WRITE) && pak_is_unchanged()));
            CHECK(at > 3 || err == PAK_ERR_MEMORY);
            CHECK(err == PAK_OK || path[0] == '\0');
            CHECK(err == PAK_OK || system("test -z \"$(find menu/pak_backups -type f)\"") == 0);
        }
    }
}

/** The ID names more banks than there are. A backup has those that exist, and nothing else is copied or changed. */
static void test_id_too_large (void) {
    for (int banks = 1; banks <= 2; banks++) {
        for (int no_select = 0; no_select < 3 - banks; no_select++) {
            for (int named = banks * 2; named <= 4; named *= 2) {
                insert_with_saves(0, named, 2);
                sim[0].banks = banks;
                sim[0].no_select = no_select;
                memcpy(header, sim[0].data, sizeof(header));
                memcpy(before, sim[0].data, sizeof(before));
                const pak_change_t change = { .type = PAK_CHANGE_DELETE_NOTE, .index = 1, .header = header, .reason = "before delete" };
                CHECK(pak_backup_create(0, 0, path, NULL) == PAK_OK && file_has(path, before, banks * BANK) && pak_is_unchanged());
                CHECK(pak_backup_note(0, header, 1, 0, path, NULL) == PAK_ERR_WRONG_SIZE && !path[0] && pak_is_unchanged());
                CHECK(pak_change_apply(0, &change, 0, path, NULL) == PAK_ERR_WRONG_SIZE && !path[0] && pak_is_unchanged());
            }
        }
    }
}

static void swap_pak (void) { sim_insert(0, sim[0].banks); }
static void lose_restore_file (void) { CHECK(truncate("restore.pak", BANK / 2) == 0); }
static void change_restore_file (void) {
    FILE *f = fopen("restore.pak", "r+b");
    CHECK(f && fseek(f, -1000, SEEK_END) == 0 && fputs("changed", f) >= 0 && fclose(f) == 0);
}
static void lose_backup (void) { CHECK(truncate("./menu/pak_backups/Pak AARIO KART 64 +2 before restore.pak", 0) == 0); }

static void damage_new_backup (void) {
    FILE *f = fopen("./menu/pak_backups/Pak AARIO KART 64 +2 before restore.pak.tmp", "r+b");
    CHECK(f && fseek(f, 1000, SEEK_SET) == 0 && fputs("damaged", f) >= 0 && fclose(f) == 0);
}

/** The number of transfers that a step takes, to stop it in the middle. */
static int commands_to_restore (const pak_change_t *change) {
    int start = sim_commands;
    CHECK(change_from_menu(0, change, 0, path, NULL) == PAK_OK);
    return sim_commands - start;
}

static float last_progress;
static const char *last_message;
static bool bar_was_wrong;

/** Each message has a bar of its own. It starts at the left and never goes back. */
static void watch_bar (float progress, const char *message) {
    bool is_new = !last_message || strcmp(message, last_message) != 0;
    bar_was_wrong |= is_new ? progress > 0.01f : progress < last_progress || progress >= 1.0f;
    last_progress = progress;
    last_message = message;
}

// Reading this bank of restore.pak fails while the pak is written, and then always until the file is opened again.
static int failing_bank = -1;
static int failures;            // how many times it still fails
static int reads_of_bank;
static FILE *restore_file;
static bool restore_file_failed;

FILE *__real_fopen (const char *path, const char *mode);
size_t __real_fread (void *data, size_t size, size_t count, FILE *f);
int __real_fclose (FILE *f);

FILE *__wrap_fopen (const char *path, const char *mode) {
    FILE *f = __real_fopen(path, mode);
    if (f && failing_bank >= 0 && strcmp(path, "restore.pak") == 0) {
        restore_file = f;
        restore_file_failed = false;
    }
    return f;
}

size_t __wrap_fread (void *data, size_t size, size_t count, FILE *f) {
    if (f && f == restore_file) {
        // The first time is the check before anything is written.
        if (size * count == BANK && ftell(f) == failing_bank * BANK && reads_of_bank++ > 0 && failures > 0) {
            failures--;
            restore_file_failed = true;
        }
        if (restore_file_failed) {
            return 0;
        }
    }
    return __real_fread(data, size, count, f);
}

int __wrap_fclose (FILE *f) {
    restore_file = f == restore_file ? NULL : restore_file;
    return __real_fclose(f);
}

/** Reading the file fails once, or every time. */
static void test_failing_card (int banks, const uint8_t *restored) {
    const int at[] = { 0, banks / 2, banks - 1 };
    size_t size = banks * BANK;
    char other_path[PAK_BACKUP_PATH_LENGTH];
    pak_change_t change = { .type = PAK_CHANGE_REPLACE, .banks = banks, .reason = "before restore" };
    for (int i = 0; i < 6; i++) {
        bool once = i < 3;
        int all = once ? 1 : 1000;
        clear_backups();
        insert_with_saves(0, banks, 3);
        CHECK(pak_file_save("restore.pak", restored, size) == PAK_OK);
        int bank = failing_bank = at[i % 3];
        failures = all;
        reads_of_bank = 0;
        change.path = "restore.pak";
        pak_err_t err = change_from_menu(0, &change, 0, path, NULL);
        failing_bank = -1;
        CHECK(all - failures == (once ? 1 : 2) && restore_file == NULL && file_has(path, before, size));
        if (once) {
            CHECK(err == PAK_OK && memcmp(sim[0].data, restored, size) == 0);
        } else if (bank == 0) {
            CHECK(err == PAK_ERR_FILE_READ && pak_is_unchanged());
        } else {
            int done = bank * BANK;
            CHECK(err == PAK_ERR_FILE_LOST && strstr(pak_error_text(err), "half restored"));
            CHECK(memcmp(sim[0].data + 32, restored + 32, done - 32) == 0 && memcmp(sim[0].data + done, before + done, size - done) == 0);
        }
        // Once the card works again, both the file and the backup go on this pak.
        CHECK(change_from_menu(0, &change, 0, other_path, NULL) == PAK_OK && memcmp(sim[0].data, restored, size) == 0);
        change.path = path;
        CHECK(change_from_menu(0, &change, 0, other_path, NULL) == PAK_OK && pak_is_unchanged());
    }
}

/** The header claims four banks, but there is only one. */
static void test_erase_wrong_size (void) {
    clear_backups();
    sim_reset();
    sim_insert(0, 1);
    static uint8_t claims_four[4 * BANK];
    pak_image_format(claims_four, 4, (uint8_t[24]){1});
    memcpy(sim[0].data, claims_four, BANK);
    memcpy(before, sim[0].data, BANK);
    pak_change_t change = { .type = PAK_CHANGE_ERASE, .reason = "before erase" };
    CHECK(change_from_menu(0, &change, 0, path, NULL) == PAK_OK && file_has(path, before, BANK));
    CHECK(pak_image_list(sim[0].data, &contents) && contents.banks == 1 && contents.count == 0);
}

/** Whole paks, in memory for one bank at a time, with an error in the middle of each step. */
static void test_banks (int banks) {
    static uint8_t restored[4 * BANK], saved[4 * BANK];
    const char *backup = "./menu/pak_backups/Pak AARIO KART 64 +2 before restore.pak";
    size_t size = banks * BANK;
    clear_backups();
    sim_reset();
    insert_with_saves(0, banks, 1);
    memcpy(restored, before, sizeof(restored));
    CHECK(pak_file_save("restore.pak", restored, size) == PAK_OK);
    CHECK(pak_file_check("restore.pak", &contents, &(int){0}) == PAK_OK && contents.banks == banks && contents.count == 1);
    insert_with_saves(0, banks, 3);
    memcpy(saved, before, sizeof(saved));
    pak_change_t change = { .type = PAK_CHANGE_REPLACE, .path = "restore.pak", .banks = banks, .reason = "before restore" };

    largest = 0;
    int all = commands_to_restore(&change);
    CHECK(memcmp(sim[0].data, restored, size) == 0 && strcmp(path, backup) == 0 && file_has(path, before, size));
    CHECK(largest <= BANK);
    // The backup goes back the same way.
    change.path = "saved.pak";
    CHECK(pak_file_save("saved.pak", saved, size) == PAK_OK && change_from_menu(0, &change, 0, path, NULL) == PAK_OK && pak_is_unchanged());
    largest = 0;
    CHECK(pak_backup_create(0, 0, path, NULL) == PAK_OK && file_has(path, before, size) && largest <= BANK);
    change.path = "restore.pak";

    // The bar with a backup, and for an empty pak without one. That one is read while it is written.
    for (int saves = 3; saves >= 0; saves -= 3) {
        insert_with_saves(0, banks, saves);
        last_message = NULL;
        bar_was_wrong = false;
        CHECK(change_from_menu(0, &change, 0, path, watch_bar) == PAK_OK && !bar_was_wrong);
        CHECK(strcmp(last_message, "Writing the Controller Pak") == 0 && last_progress > (banks - 0.5f) / banks);
    }

    // The pak goes away or is swapped while it is read: no backup is left, not even half of one.
    int to_read = (size / PAK_BLOCK_SIZE) + 8;
    void (*const actions[]) (void) = { remove_pak, swap_pak };
    for (int i = 0; i < 2; i++) {
        for (int at = 50; at < to_read; at += at < 130 ? 4 : to_read / 7) {
            clear_backups();
            sim_reset();
            insert_with_saves(0, banks, 3);
            sim_action = actions[i];
            sim_action_at = at;
            sim_writes = 0;
            CHECK(pak_backup_create(0, 0, path, NULL) == (i == 0 ? PAK_ERR_MISSING : PAK_ERR_CHANGED));
            CHECK(path[0] == '\0' && sim_writes == 0 && system("test -z \"$(find menu/pak_backups -name '*.pak*')\"") == 0);
        }
    }

    // The card gets full in the last bank of the backup.
    clear_backups();
    insert_with_saves(0, banks, 3);
    signal(SIGXFSZ, SIG_IGN);
    struct rlimit limit, small;
    getrlimit(RLIMIT_FSIZE, &limit);
    small = limit;
    small.rlim_cur = size - (BANK / 2);
    setrlimit(RLIMIT_FSIZE, &small);
    pak_err_t err = change_from_menu(0, &change, 0, path, NULL);
    pak_err_t backup_err = pak_backup_create(0, 0, path, NULL);
    setrlimit(RLIMIT_FSIZE, &limit);
    CHECK(err == PAK_ERR_FILE_WRITE && backup_err == PAK_ERR_FILE_WRITE && pak_is_unchanged());
    CHECK(system("test -z \"$(find menu/pak_backups -name '*.pak*')\"") == 0);

    // The card keeps something else than what was written. That only shows when it is read back.
    int start = sim_commands;
    CHECK(pak_backup_create(0, 0, path, NULL) == PAK_OK);
    clear_backups();        // or the same backup is used again
    // Before a change, the banks are counted too.
    int change_commands = sim_commands - start + find_commands(banks) - find_commands(0);
    sim_action = damage_new_backup;
    sim_action_at = change_commands - 4;
    CHECK(change_from_menu(0, &change, 0, path, NULL) == PAK_ERR_FILE_WRITE && pak_is_unchanged() && path[0] == '\0');
    CHECK(file_is_missing(backup) && sim_action_at == -1);

    // The file is too short, which is noticed before anything is written.
    lose_restore_file();
    CHECK(change_from_menu(0, &change, 0, path, NULL) == PAK_ERR_FILE_DAMAGED && pak_is_unchanged());

    // The pak goes away at any time: it has what it had, or the backup is complete.
    for (int at = 20; at < all; at += all / 23) {
        clear_backups();
        sim_reset();
        insert_with_saves(0, banks, 3);
        CHECK(pak_file_save("restore.pak", restored, size) == PAK_OK);
        sim_action = remove_pak;
        sim_action_at = at;
        CHECK(change_from_menu(0, &change, 0, path, NULL) == PAK_ERR_MISSING);
        CHECK(pak_is_unchanged() || (strcmp(path, backup) == 0 && file_has(path, before, size)));
    }

    test_no_memory(banks);
    test_failing_card(banks, restored);

    // The file gets lost while the pak is written.
    int middle = (size / PAK_BLOCK_SIZE) + 300;
    clear_backups();
    sim_reset();
    insert_with_saves(0, banks, 3);
    sim_action = lose_restore_file;
    sim_action_at = middle;
    err = change_from_menu(0, &change, 0, path, NULL);
    CHECK(err == (banks > 1 ? PAK_ERR_FILE_LOST : PAK_OK) && file_has(path, before, size));
    // The file is another one all of a sudden.
    clear_backups();
    insert_with_saves(0, banks, 3);
    CHECK(pak_file_save("restore.pak", restored, size) == PAK_OK);
    sim_action = change_restore_file;
    sim_action_at = middle;
    CHECK(change_from_menu(0, &change, 0, path, NULL) == (banks > 1 ? PAK_ERR_FILE_LOST : PAK_OK) && file_has(path, before, size));
    // Without the backup, what the pak has now comes from the pak.
    // Each bank gets what the one before had, which is still in memory then.
    clear_backups();
    insert_with_saves(0, banks, 3);
    memcpy(restored + BANK, before, size - BANK);
    CHECK(pak_file_save("restore.pak", restored, size) == PAK_OK);
    sim_action = lose_backup;
    sim_action_at = middle;
    CHECK(change_from_menu(0, &change, 0, path, NULL) == PAK_OK && memcmp(sim[0].data, restored, size) == 0);

    // An empty pak needs no backup. What was left on its pages goes too.
    insert_with_saves(0, banks, 0);
    CHECK(change_from_menu(0, &change, 0, path, NULL) == PAK_OK && path[0] == '\0' && memcmp(sim[0].data, restored, size) == 0);

    // A save on the last pages.
    insert_with_saves(0, banks, 0);
    int free_pages = pak_image_list(sim[0].data, &contents) ? contents.free_pages : 0;
    for (int i = 0; i < 4; i++) {
        add_save(0, 'A' + i, i < 3 ? (free_pages - 20) / 3 > 50 ? 50 : (free_pages - 20) / 3 : 20);
    }
    memcpy(header, sim[0].data, sizeof(header));
    size_t note_size_now;
    uint8_t *expected = extract_note(sim[0].data, 3, &note_size_now);
    CHECK(expected && pak_backup_note(0, header, 3, 0, path, NULL) == PAK_OK && file_has(path, expected, note_size_now));
    free(expected);
    sim_action = swap_pak;
    sim_action_at = middle / 2;
    CHECK(pak_backup_note(0, header, 3, 0, path, NULL) == PAK_ERR_CHANGED && path[0] == '\0');
}

/** Backups of an earlier version stay where they are, so there are two folders for each kind. */
static void test_folders (void) {
    static const char *const folders[] = { "./menu/pak_backups", "./cpak_saves", "./menu/pak_backups/notes", "./cpak_saves/notes" };
    bool of_notes;
    for (int i = 0; i < 4; i++) {
        CHECK(strcmp(pak_backup_get_folder(i, &of_notes), folders[i]) == 0 && of_notes == (i >= 2));
    }
    CHECK(pak_backup_get_folder(4, &of_notes) == NULL && file_is_missing("./cpak_saves"));
}

int main (void) {
    setenv("TZ", "UTC", 1);
    pak_backup_init("./");
    virtual_pak_init("./");
    virtual_pak_use_folder("./menu/virtual_paks");
    test_backup();
    test_files();
    test_changes();
    test_add_save();
    test_folders();
    __sanitizer_install_malloc_and_free_hooks(note_size, note_free);
    for (int banks = 1; banks <= 4; banks *= 2) {
        test_banks(banks);
    }
    test_erase_wrong_size();
    test_id_too_large();
    return 0;
}
