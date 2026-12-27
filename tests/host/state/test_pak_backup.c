#include <sys/stat.h>

#include "host.h"
#include "libdragon.h"
#include "menu/pak_backup.h"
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
    CHECK(pak_file_load("good.pak", &data, &banks) == PAK_OK && banks == 1 && memcmp(data, sim[0].data, BANK) == 0);
    free(data);

    // An emulator stores four paks in one file.
    static uint8_t four[4 * BANK];
    memset(four, 0xFF, sizeof(four));
    memcpy(four, sim[0].data, BANK);
    CHECK(pak_file_save("four.mpk", four, sizeof(four)) == PAK_OK);
    CHECK(pak_file_load("four.mpk", &data, &banks) == PAK_OK && banks == 1);
    free(data);

    // Cut short, garbage, empty, missing, unreadable.
    CHECK(pak_file_save("short.pak", sim[0].data, BANK - 1) == PAK_OK);
    CHECK(pak_file_load("short.pak", &data, &banks) == PAK_ERR_FILE_DAMAGED && !data);
    memset(four, 0x5A, sizeof(four));
    CHECK(pak_file_save("garbage.pak", four, BANK) == PAK_OK);
    CHECK(pak_file_load("garbage.pak", &data, &banks) == PAK_ERR_FILE_DAMAGED && !data);
    write_file("empty.pak", "");
    CHECK(pak_file_load("empty.pak", &data, &banks) == PAK_ERR_FILE_DAMAGED);
    CHECK(pak_file_load("missing.pak", &data, &banks) == PAK_ERR_FILE_READ);
    break_file("broken.pak");
    CHECK(pak_file_load("broken.pak", &data, &banks) == PAK_ERR_FILE_READ);
    // Power was lost just before the new file got its name.
    CHECK(rename("good.pak", "good.pak.tmp") == 0);
    CHECK(pak_file_load("good.pak", &data, &banks) == PAK_OK);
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
    change = (pak_change_t) { .type = PAK_CHANGE_REPLACE, .data = data, .banks = 4, .header = header, .reason = "before restore" };
    CHECK(pak_change_apply(0, &change, NOW, path, NULL) == PAK_ERR_TOO_SMALL && pak_is_unchanged());

    // A small one on a pak with 4 banks. All of what was there is in the backup.
    insert_with_saves(0, 1, 2);
    memcpy(data, sim[0].data, BANK);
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
    CHECK(pak_change_apply(0, &change, NOW, path, NULL) == PAK_OK);
    CHECK(pak_note_header_parse("NFZE.01-TWO", note));
    memcpy(before, sim[0].data, sizeof(before));
    CHECK(pak_change_apply(0, &change, NOW, path, NULL) == PAK_ERR_NO_ROOM && pak_is_unchanged());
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
        CHECK(pak_change_apply(0, &change, NOW, path, NULL) == PAK_OK && file_has(path, before, banks * BANK));
        CHECK(pak_image_list(sim[0].data, &contents) && contents.count == 4 && contents.notes[3].pages == 31);
        for (int i = 0; i < 4; i++) {
            size_t size, old_size;
            uint8_t *is = pak_image_extract_note(sim[0].data, i, &size);
            uint8_t *was = i < 3 ? pak_image_extract_note(before, i, &old_size) : NULL;
            CHECK(is && (was ? size == old_size && memcmp(is, was, size) == 0 : memcmp(is, note, sizeof(note)) == 0));
            for (size_t n = sizeof(note); i == 3 && n < size; n++) {
                CHECK(is[n] == 0);
            }
            free(is);
            free(was);
        }
    }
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
    return 0;
}
