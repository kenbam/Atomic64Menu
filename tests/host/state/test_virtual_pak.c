#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "change_from_menu.h"
#include "host.h"
#include "rdk.h"
#include "libdragon/pak_detect.h"
#include "load_pak.h"
#include "menu/pak_backup.h"
#include "menu/virtual_pak.h"
#include "put_note.h"
#include "sim_pak.h"
#include "utils/fs.h"

#define SLOT_1      "./menu/virtual_paks/GAME/slot01.pak"
#define SLOT_2      "./menu/virtual_paks/GAME/slot02.pak"
#define SESSION     "./menu/virtual_pak_session.ini"
#define BACKUP      "./menu/virtual_paks/_controller1_physical_backup.pak"

static menu_t menu;
static uint8_t own[4 * BANK];
static uint8_t played[4 * BANK];

bool rom_info_get_stable_id (const rom_info_t *rom_info, char *out, size_t out_len) {
    snprintf(out, out_len, "GAME");
    return true;
}

bool rom_info_get_stable_id_for_path (const char *path, char *out, size_t out_len) { return false; }

static int count_open_files (bool close_them) {
    int count = 0;
    for (int fd = 3; fd < 1024; fd++) {
        if (fcntl(fd, F_GETFD) != -1) {
            count++;
            if (close_them) {
                close(fd);
            }
        }
    }
    return count;
}

/** The simulated power cut jumps out of functions that have files open. */
static void after_power_cut (void) {
    sim_cut_after = -1;
    count_open_files(true);
}

static void insert_own_pak (int port, int banks) {
    uint8_t serial[24];
    pak_new_serial(serial);
    sim_insert(port, banks);
    pak_image_format(sim[port].data, banks, serial);
    // Never used as free space by the test, so any byte that gets lost shows.
    for (int i = PAK_HEADER_PAGES(banks) * PAK_PAGE_SIZE; i < banks * BANK; i++) {
        sim[port].data[i] = rand();
    }
    memcpy(own, sim[port].data, sizeof(own));
}

static bool is_own (int port) {
    return memcmp(own, sim[port].data, sim[port].banks * BANK) == 0;
}

static pak_err_t launch (void) {
    return virtual_pak_prepare_launch(&menu, NULL);
}

static void restart_menu (void) {
    sim_restart();
    virtual_pak_init("./");
}

static pak_err_t finish (void) {
    // The menu starts again after a game, and only knows what the ID says.
    restart_menu();
    return virtual_pak_finish(0, NULL);
}

// What a game does: it changes a save. The first block only changes on some paks, see select_first_bank().
static void play (int port) {
    uint8_t note[PAK_NOTE_HEADER_SIZE + (3 * PAK_PAGE_SIZE)];
    CHECK(pak_note_header_parse("GAME.01-SAVE", note));
    for (size_t i = PAK_NOTE_HEADER_SIZE; i < sizeof(note); i++) {
        note[i] = rand();
    }
    CHECK(put_note(sim[port].data, note, sizeof(note)));
    memcpy(played, sim[port].data, sizeof(played));
}

static bool slot_is_played (const char *path) {
    uint8_t *data;
    int banks;
    CHECK(load_pak(path, &data, &banks) == PAK_OK);
    bool same = memcmp(data + 32, played + 32, BANK - 32) == 0;
    free(data);
    return same;
}

static void start_over (int banks) {
    remove(SLOT_1);
    remove(SLOT_2);
    remove(SESSION);
    remove(SESSION ".tmp");
    remove(BACKUP);
    sim_reset();
    insert_own_pak(0, banks);
    menu.load.rom_info.settings.virtual_pak_enabled = true;
    menu.load.rom_info.settings.virtual_pak_slot = 1;
}

static void test_normal (int banks) {
    start_over(banks);
    CHECK(launch() == PAK_OK && virtual_pak_is_pending(NULL) && !is_own(0));
    CHECK(virtual_pak_owns_label(sim[0].data));
    play(0);

    // Counting the banks would write to the marker, also of a pak that the game broke.
    sim_pak_t before = sim[0];
    char path[256];
    pak_change_t change = { .type = PAK_CHANGE_ERASE, .reason = "before erase" };
    sim_writes = 0;
    CHECK(change_from_menu(0, &change, 0, path, NULL) == PAK_ERR_IN_USE);
    memset(sim[0].data + 32, 0xFF, BANK / 2);
    CHECK(change_from_menu(0, &change, 0, path, NULL) == PAK_ERR_IN_USE && pak_backup_create(0, 0, path, NULL) == PAK_ERR_IN_USE);
    CHECK(memcmp(sim[0].data, before.data, 32) == 0);
    sim[0] = before;
    CHECK(finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1) && !virtual_pak_is_pending(NULL));

    // The next time the progress is there, and in the other pak it isn't.
    CHECK(launch() == PAK_OK && memcmp(sim[0].data + 32, played + 32, BANK - 32) == 0);
    CHECK(finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1));
    menu.load.rom_info.settings.virtual_pak_slot = 2;
    CHECK(launch() == PAK_OK && finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1) && !slot_is_played(SLOT_2));
}

/** Selects the first bank like games do. Some paks take that for a write to their first block. */
static void select_first_bank (int port) {
    if (sim[port].no_select) {
        memset(sim[port].data, 0, 32);
        memset(played, 0, 32);
    }
}

static void test_wiped_marker (void) {
    // The power goes at every write on the way back, and once more after that.
    for (int at = 0;; at++) {
        start_over(1);
        sim[0].no_select = true;
        CHECK(launch() == PAK_OK);
        play(0);
        select_first_bank(0);
        CHECK(!virtual_pak_owns_label(sim[0].data));
        volatile bool done = false;
        sim_cut_after = at;
        if (setjmp(sim_power_cut) == 0) {
            CHECK(finish() == PAK_OK);
            done = true;
        }
        after_power_cut();
        sim_cut_after = at % 50;
        if (setjmp(sim_power_cut) == 0) {
            CHECK(finish() == PAK_OK);
        }
        after_power_cut();
        CHECK(finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1) && !virtual_pak_is_pending(NULL));
        if (done) {
            CHECK(at > 100);
            break;
        }
    }

    // Another pak without a label isn't it, and a marked one goes first.
    start_over(1);
    CHECK(launch() == PAK_OK);
    play(0);
    sim_pak_t used = sim[0];
    static uint8_t mine[BANK];
    memcpy(mine, own, BANK);
    insert_own_pak(0, 1);
    memset(sim[0].data, 0, 32);
    memcpy(own, sim[0].data, BANK);
    CHECK(finish() == PAK_ERR_OTHER_PAK && is_own(0));
    sim[0] = used;
    memset(sim[0].data, 0, 32);
    sim_pak_t copy = sim[0];
    sim[2] = used;
    memcpy(own, mine, BANK);
    CHECK(finish() == PAK_OK && is_own(2) && slot_is_played(SLOT_1) && memcmp(sim[0].data, copy.data, BANK) == 0);

    // The virtual pak was once made from the player's own one, so the ID can't tell them apart.
    start_over(1);
    memset(sim[0].data, 0, 32);
    memcpy(own, sim[0].data, BANK);
    CHECK(pak_file_save(SLOT_1, own, BANK) == PAK_OK && launch() == PAK_OK);
    play(0);
    memset(sim[0].data, 0, 32);
    copy = sim[0];
    CHECK(finish() != PAK_OK && memcmp(sim[0].data, copy.data, BANK) == 0 && virtual_pak_is_pending(NULL));
}

// The power goes at every write to the pak and every rename on the card.
static void test_power_cuts (void) {
    int cuts = 0;
    for (int at = 0;; at++) {
        start_over(1);
        CHECK(launch() == PAK_OK);
        play(0);
        CHECK(finish() == PAK_OK);
        uint8_t last[BANK];
        memcpy(last, played, BANK);

        sim_cut_after = at;
        volatile bool in_game = false;
        if (setjmp(sim_power_cut) == 0) {
            CHECK(launch() == PAK_OK);
            in_game = true;
            play(0);
            CHECK(finish() == PAK_OK);
            break;
        }
        after_power_cut();
        cuts++;
        if (!in_game) {
            memcpy(played, last, BANK);
        }
        // And once more while it puts things right.
        sim_cut_after = at % 50;
        if (setjmp(sim_power_cut) == 0) {
            CHECK(finish() == PAK_OK);
        }
        after_power_cut();
        CHECK(finish() == PAK_OK);
        CHECK(is_own(0) && slot_is_played(SLOT_1) && !virtual_pak_is_pending(NULL));
    }
    CHECK(cuts > 1000);
}

static bool file_has (const char *path, const uint8_t *expected, size_t expected_size) {
    static uint8_t data[(4 * BANK) + 1];
    FILE *f = fopen(path, "rb");
    size_t size = f ? fread(data, 1, sizeof(data), f) : 0;
    if (f) {
        fclose(f);
    }
    return size == expected_size && memcmp(data, expected, size) == 0;
}

static bool file_has_own (const char *path, int banks) { return file_has(path, own, banks * BANK); }

static bool slot_has_banks (const char *path, int banks) {
    uint8_t *data;
    int count;
    CHECK(load_pak(path, &data, &count) == PAK_OK);
    bool same = count == banks && memcmp(data + 32, played + 32, (banks * BANK) - 32) == 0;
    free(data);
    return same;
}

static int count_backups (const char *reason, const uint8_t *expected, int banks) {
    int kept = 0;
    directory_t info;
    for (directory_result_t result = directory_first(&info, "./menu/pak_backups"); result == DIRECTORY_MORE; result = directory_next(&info)) {
        char path[600];
        snprintf(path, sizeof(path), "./menu/pak_backups/%s", info.name);
        kept += strstr(info.name, reason) && file_has(path, expected, banks * BANK);
    }
    return kept;
}

static int count_own_backups (int banks) { return count_backups("own saves", own, banks); }

/** A virtual pak with more banks can only come from a file that the player put there. */
static void start_over_with (int own_banks, int virtual_banks) {
    start_over(virtual_banks);
    CHECK(pak_file_save(SLOT_1, own, virtual_banks * BANK) == PAK_OK);
    insert_own_pak(0, own_banks);
}

// Part of the address sanitizer, but its header is missing on some systems
int __sanitizer_install_malloc_and_free_hooks (void (*on_malloc) (const volatile void *, size_t), void (*on_free) (const volatile void *));

static size_t largest;

// host.c loads small files with 1 MB.
static void note_size (const volatile void *data, size_t size) { largest = size > largest && size != 1024 * 1024 ? size : largest; }
static void note_free (const volatile void *data) {}
static void remove_pak (void) { sim[0].type = JOYPAD_ACCESSORY_TYPE_NONE; }

static void test_banks (int own_banks, int virtual_banks) {
    CHECK(count_open_files(false) == 0);
    start_over_with(own_banks, virtual_banks);
    largest = 0;
    CHECK(launch() == PAK_OK && file_has_own(BACKUP, own_banks));
    play(0);
    CHECK(finish() == PAK_OK && largest <= BANK);
    CHECK(is_own(0) && slot_has_banks(SLOT_1, virtual_banks) && file_is_missing(BACKUP));
    // Nothing new: the file stays, and so does the pak.
    CHECK(launch() == PAK_OK && finish() == PAK_OK && is_own(0) && slot_has_banks(SLOT_1, virtual_banks));

    // The power goes now and then, and once more while the menu puts things right.
    for (int at = 0;; at += own_banks == 1 ? 53 : 211) {
        start_over_with(own_banks, virtual_banks);
        memcpy(played, sim[0].data, sizeof(played));
        volatile bool in_game = false;
        sim_cut_after = at;
        if (setjmp(sim_power_cut) == 0) {
            CHECK(launch() == PAK_OK);
            in_game = true;
            play(0);
            CHECK(finish() == PAK_OK);
            break;
        }
        after_power_cut();
        sim_cut_after = at % 700;
        if (setjmp(sim_power_cut) == 0) {
            CHECK(finish() == PAK_OK);
        }
        after_power_cut();
        CHECK(finish() == PAK_OK && is_own(0) && !virtual_pak_is_pending(NULL));
        CHECK(!in_game || slot_has_banks(SLOT_1, virtual_banks));
    }
    sim_cut_after = -1;
}

/** Emulators make files with four paks. The game gets the first one, and the others stay on the card. */
static void test_file_with_four_paks (void) {
    static uint8_t file[4 * BANK];
    start_over(1);
    for (int i = 0; i < 4; i++) {
        memcpy(file + (i * BANK), own, BANK);
        file[(i * BANK) + (20 * PAK_PAGE_SIZE)] = i;
    }
    CHECK(pak_file_save(SLOT_1, file, sizeof(file)) == PAK_OK);
    insert_own_pak(0, 1);
    CHECK(launch() == PAK_OK && finish() == PAK_OK && is_own(0) && file_has(SLOT_1, file, sizeof(file)));

    for (int at = 0;; at += 7) {
        file[21 * PAK_PAGE_SIZE]++;      // so that each round has another file
        CHECK(pak_file_save(SLOT_1, file, sizeof(file)) == PAK_OK && launch() == PAK_OK);
        play(0);
        volatile bool done = false;
        sim_cut_after = at;
        if (setjmp(sim_power_cut) == 0) {
            CHECK(finish() == PAK_OK);
            done = true;
        }
        after_power_cut();
        CHECK(finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1) && count_backups("more paks", file, 4) == 1);
        if (done) {
            break;
        }
    }
}

/** Until the player's own saves are back, no other virtual pak starts, and the only copy of them stays. */
static void check_way_back_is_kept (int banks) {
    CHECK(virtual_pak_is_pending(NULL) && file_has_own(BACKUP, banks));
    sim_pak_t before = sim[0];
    for (int slot = 1; slot <= 2; slot++) {
        menu.load.rom_info.settings.virtual_pak_slot = slot;
        sim[0].type = JOYPAD_ACCESSORY_TYPE_NONE;
        CHECK(launch() == PAK_ERR_WAITING);
        uint8_t mine[4 * BANK];
        memcpy(mine, own, sizeof(mine));
        insert_own_pak(0, banks);       // of someone else
        CHECK(launch() == PAK_ERR_WAITING && is_own(0));
        memcpy(own, mine, sizeof(mine));
        sim[0] = before;
    }
    menu.load.rom_info.settings.virtual_pak_slot = 1;
    CHECK(file_is_missing(SLOT_2) && virtual_pak_is_pending(NULL) && file_has_own(BACKUP, banks));
}

/** The game ran with the virtual pak, and then something fails on the way back. */
static void test_way_back_fails (int banks) {
    // The pak goes away at any time.
    int all = 0;
    for (int at = 5; all == 0 || at < all; at += all == 0 ? 0 : all / 29) {
        start_over_with(banks, banks);
        CHECK(launch() == PAK_OK);
        play(0);
        if (all == 0) {
            int start = sim_commands;
            CHECK(finish() == PAK_OK);
            all = sim_commands - start;
            continue;
        }
        sim_action = remove_pak;
        sim_action_at = at;
        CHECK(finish() == PAK_ERR_MISSING);
        sim_action_at = -1;
        sim[0].type = JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK;
        if (!file_is_missing(BACKUP)) {
            check_way_back_is_kept(banks);
        }
        CHECK(finish() == PAK_OK && is_own(0) && slot_has_banks(SLOT_1, banks) && !virtual_pak_is_pending(NULL));
    }

    // The card takes no virtual pak, or no session.
    const char *files[] = { SLOT_1, SESSION };
    for (int i = 0; i < 2; i++) {
        start_over_with(banks, banks);
        CHECK(launch() == PAK_OK);
        play(0);
        fill_card(files[i]);
        CHECK(finish() == PAK_ERR_FILE_WRITE && memcmp(sim[0].data, played, banks * BANK) == 0);
        check_way_back_is_kept(banks);
        remove(SLOT_1 ".tmp");
        remove(SESSION ".tmp");
        CHECK(finish() == PAK_OK && is_own(0) && slot_has_banks(SLOT_1, banks));
    }

    // The player stops waiting. The next virtual pak leaves that copy alone.
    start_over_with(banks, banks);
    CHECK(launch() == PAK_OK);
    char path[256];
    CHECK(virtual_pak_give_up(0, path, sizeof(path)) == PAK_OK && file_has_own(path, banks));
    uint8_t mine[4 * BANK];
    memcpy(mine, own, sizeof(mine));
    insert_own_pak(0, banks);
    CHECK(launch() == PAK_OK && finish() == PAK_OK && is_own(0));
    memcpy(own, mine, sizeof(mine));
    CHECK(file_has_own(path, banks));

    // The session is gone as well, but the copy is still there.
    start_over_with(banks, banks);
    CHECK(launch() == PAK_OK && remove(SESSION) == 0);
    memcpy(mine, own, sizeof(mine));
    insert_own_pak(0, banks);
    CHECK(launch() == PAK_OK);
    memcpy(own, mine, sizeof(mine));
    CHECK(count_own_backups(banks) == 1 && finish() == PAK_OK && count_own_backups(banks) == 1);
}

static void test_other_paks (void) {
    // Another pak in the controller stays as it is, and so do all files.
    start_over(1);
    CHECK(launch() == PAK_OK);
    play(0);
    static uint8_t mine[BANK];
    static sim_pak_t other;
    memcpy(mine, own, BANK);
    sim_pak_t used = sim[0];
    insert_own_pak(0, 1);
    other = sim[0];
    CHECK(finish() == PAK_ERR_OTHER_PAK && is_own(0) && virtual_pak_is_pending(NULL) && !slot_is_played(SLOT_1));
    CHECK(launch() == PAK_ERR_WAITING && is_own(0));
    // A game without a virtual pak can use that other pak.
    menu.load.rom_info.settings.virtual_pak_enabled = false;
    CHECK(launch() == PAK_OK && is_own(0) && virtual_pak_is_pending(NULL));

    // The right pak in another controller. A normal game gets the player's own saves back too.
    sim[2] = used;
    memcpy(own, mine, BANK);
    CHECK(launch() == PAK_OK && is_own(2) && slot_is_played(SLOT_1) && !virtual_pak_is_pending(NULL));
    CHECK(memcmp(sim[0].data, other.data, BANK) == 0);

    // A copy of the player's own pak is in an earlier controller.
    start_over(1);
    CHECK(launch() == PAK_OK);
    play(0);
    sim[3] = sim[0];
    memcpy(sim[0].data, own, BANK);
    CHECK(finish() == PAK_OK && is_own(0) && is_own(3) && slot_is_played(SLOT_1));

    // No pak, a Rumble Pak.
    start_over(1);
    sim[0].type = JOYPAD_ACCESSORY_TYPE_RUMBLE_PAK;
    CHECK(launch() == PAK_ERR_NEEDS_PAK && !virtual_pak_is_pending(NULL));
}

static void test_card_errors (void) {
    // The card is full: don't start, and leave the pak alone.
    const char *files[] = { SLOT_1, BACKUP, SESSION };
    for (int i = 0; i < 3; i++) {
        start_over(1);
        fill_card(files[i]);
        CHECK(launch() == PAK_ERR_FILE_WRITE && is_own(0) && !virtual_pak_is_pending(NULL));
    }

    // It gets full during the game: the progress stays on the pak until there is room.
    start_over(1);
    CHECK(launch() == PAK_OK);
    play(0);
    fill_card(SLOT_1);
    CHECK(finish() == PAK_ERR_FILE_WRITE && memcmp(sim[0].data, played, BANK) == 0);
    remove(SLOT_1 ".tmp");
    CHECK(finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1));

    // The backup got damaged on the card: don't put it on the pak.
    CHECK(launch() == PAK_OK);
    FILE *f = fopen(BACKUP, "rb+");
    CHECK(f && fseek(f, 5000, SEEK_SET) == 0 && fputc(own[5000] ^ 1, f) != EOF && fclose(f) == 0);
    CHECK(finish() == PAK_ERR_FILE_DAMAGED && virtual_pak_is_pending(NULL) && !is_own(0));

    // The virtual pak can't be read: don't replace it with a new one.
    start_over(1);
    break_file(SLOT_1);
    CHECK(launch() == PAK_ERR_FILE_READ && is_own(0) && file_is_broken(SLOT_1));
    start_over(1);
    write_file(SLOT_1, "garbage");
    CHECK(launch() == PAK_ERR_FILE_DAMAGED && is_own(0) && file_is(SLOT_1, "garbage"));

    // A game that leaves garbage doesn't get to replace the last good progress.
    start_over(1);
    CHECK(launch() == PAK_OK);
    play(0);
    CHECK(finish() == PAK_OK && launch() == PAK_OK);
    memset(sim[0].data + 32, 0x99, BANK - 32);
    CHECK(finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1));
    CHECK(!file_is_missing("./menu/pak_backups/Pak damaged by a game.pak"));
}

static void test_give_up (void) {
    start_over(1);
    CHECK(launch() == PAK_OK);
    char path[256];
    CHECK(virtual_pak_give_up(0, path, sizeof(path)) == PAK_OK && !virtual_pak_is_pending(NULL));
    uint8_t *data;
    int banks;
    CHECK(load_pak(path, &data, &banks) == PAK_OK && memcmp(data, own, BANK) == 0);
    free(data);
    // The next virtual pak doesn't touch that file.
    sim_pak_t kept = sim[0];
    CHECK(launch() == PAK_OK && finish() == PAK_OK && memcmp(sim[0].data, kept.data, BANK) == 0);
    CHECK(load_pak(path, &data, &banks) == PAK_OK && memcmp(data, own, BANK) == 0);
    free(data);
}

static void test_lost_session (void) {
    // The file can't be read: nothing starts, and nothing gets lost.
    start_over(1);
    static uint8_t saves[BANK];
    memcpy(saves, own, BANK);
    CHECK(launch() == PAK_OK);
    play(0);
    CHECK(rename(SESSION, "./session") == 0 && directory_create(SESSION) == false);
    CHECK(virtual_pak_is_pending(NULL) && finish() == PAK_ERR_FILE_READ && launch() == PAK_ERR_FILE_READ);
    // Without that pak, games start, but none with a virtual pak.
    static sim_pak_t virtual;
    virtual = sim[0];
    menu.load.rom_info.settings.virtual_pak_enabled = false;
    sim_reset();
    CHECK(!virtual_pak_is_pending(NULL) && launch() == PAK_OK);
    insert_own_pak(0, 1);
    CHECK(!virtual_pak_is_pending(NULL) && launch() == PAK_OK && is_own(0));
    menu.load.rom_info.settings.virtual_pak_enabled = true;
    CHECK(launch() == PAK_ERR_FILE_READ && is_own(0));
    sim[0] = virtual;
    memcpy(own, saves, BANK);
    CHECK(rmdir(SESSION) == 0 && rename("./session", SESSION) == 0);
    CHECK(finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1));

    // The file is gone: the player's own saves move to the other backups.
    start_over(1);
    CHECK(launch() == PAK_OK && remove(SESSION) == 0);
    remove("./menu/pak_backups/Pak own saves.pak");
    CHECK(launch() == PAK_OK);
    CHECK(count_own_backups(1) > 0 && finish() == PAK_OK);

    // The same with another pak in the controller, which has no marker.
    start_over(1);
    CHECK(launch() == PAK_OK && remove(SESSION) == 0);
    static uint8_t first[BANK];
    memcpy(first, own, BANK);
    insert_own_pak(0, 1);
    memcpy(own, first, BANK);
    int before = count_own_backups(1);
    CHECK(launch() == PAK_OK && count_own_backups(1) == before + 1 && finish() == PAK_OK);
    // After that the backup was put back, so it is not needed any more.
    CHECK(file_is_missing(BACKUP) && launch() == PAK_OK && finish() == PAK_OK && count_own_backups(1) == before + 1);

    // An empty session file is not the same as no session.
    start_over(1);
    CHECK(launch() == PAK_OK);
    fclose(fopen(SESSION, "wb"));
    CHECK(launch() == PAK_ERR_FILE_READ && virtual_pak_is_pending(NULL));

    // A damaged backup doesn't block games forever.
    start_over(1);
    CHECK(launch() == PAK_OK && pak_file_save(BACKUP, own, 100) == PAK_OK && finish() == PAK_ERR_FILE_DAMAGED);
    char path[256];
    CHECK(virtual_pak_give_up(0, path, sizeof(path)) == PAK_OK && !virtual_pak_is_pending(NULL) && !file_is_missing(path));
}

static void test_old_session (void) {
    // Written by a version without the marker: both paks have an empty first block.
    start_over(1);
    CHECK(launch() == PAK_OK && finish() == PAK_OK);
    uint8_t *data;
    int banks;
    CHECK(load_pak(SLOT_1, &data, &banks) == PAK_OK);
    memcpy(sim[0].data, data, BANK);
    free(data);
    play(0);
    for (int phase = 1; phase <= 3; phase++) {
        char text[1024];
        snprintf(text, sizeof(text), "[session]\nactive=1\nphase=%d\ncontroller=0\nslot=1\ngame_id=GAME\npak_path=%s\nbackup_path=%s\n", phase, SLOT_1, BACKUP);
        write_file(SESSION, text);
        CHECK(pak_file_save(BACKUP, own, BANK) == PAK_OK);
        memcpy(sim[0].data, played, BANK);
        sim_pak_t used = sim[0];
        sim_insert(0, 1);
        uint8_t serial[24];
        pak_new_serial(serial);
        pak_image_format(sim[0].data, 1, serial);
        CHECK(finish() == PAK_ERR_OTHER_PAK);
        sim[0] = used;
        CHECK(finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1) == (phase != 3 || slot_is_played(SLOT_1)));
    }
}

static int writes_to_other;
static void count_writes (int port, uint16_t address, bool write) { writes_to_other += port == 1 && write; }

/** The writes to the pak in controller 2 during so many game starts */
static int start_games (int count) {
    writes_to_other = 0;
    sim_log = count_writes;
    for (int i = 0; i < count; i++) {
        CHECK(launch() == PAK_OK);
    }
    sim_log = NULL;
    return writes_to_other;
}

/** While the pak with a virtual one isn't found, an unrelated pak is written to once after each start of the menu. */
static void test_unrelated_pak (void) {
    for (int kind = 0; kind < 4; kind++) {
        bool no_select = kind & 1, has_marker = kind & 2;
        start_over(4);
        CHECK(launch() == PAK_OK);
        play(0);
        static uint8_t mine[4 * BANK];
        memcpy(mine, own, sizeof(mine));
        sim_pak_t used = sim[0];
        sim[0].type = JOYPAD_ACCESSORY_TYPE_NONE;
        insert_own_pak(1, no_select ? 1 : 4);
        sim[1].no_select = no_select;
        if (has_marker) {
            memset(sim[1].data, 0x5A, 32);
            memcpy(sim[1].data, PAK_MARKER_TEXT, sizeof(PAK_MARKER_TEXT));
        }
        sim_pak_t other = sim[1];
        menu.load.rom_info.settings.virtual_pak_enabled = false;
        for (int start = 0; start < 2; start++) {
            restart_menu();
            int once = start_games(1);
            // Bank 1, then bank 0, or on a pak without banks 1, 2 and the block that was there
            CHECK(once == (has_marker ? 0 : no_select ? 3 : 2) && start_games(3) == 0);
            virtual_pak_look_again();
            CHECK(start_games(1) == once && start_games(3) == 0);
            CHECK(memcmp(sim[1].data, other.data, sizeof(other.data)) == 0 && sim[1].bank == 0 && virtual_pak_is_pending(NULL));
        }
        // The right pak goes in, with another bank selected that has an ID of its own.
        sim[0] = used;
        sim[0].bank = 2;
        sim[0].switches = 0;
        uint8_t serial[24];
        pak_new_serial(serial);
        pak_image_format(sim[0].data + (2 * BANK), 1, serial);
        CHECK(start_games(1) == 0 && !virtual_pak_is_pending(NULL) && slot_is_played(SLOT_1));
        CHECK(memcmp(sim[0].data, mine, sizeof(mine)) == 0 && memcmp(sim[1].data, other.data, sizeof(other.data)) == 0);
    }
}

/** Leave out what older versions didn't write to the session. */
static void make_session_old (void) {
    char text[2048] = "", line[600];
    FILE *f = fopen(SESSION, "r");
    CHECK(f);
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "pak_banks", 9) != 0 && strncmp(line, "backup_hash", 11) != 0) {
            CHECK(strlen(text) + strlen(line) < sizeof(text));
            strcat(text, line);
        }
    }
    fclose(f);
    write_file(SESSION, text);
}

/** Older versions believed the ID, and saved the only bank of such a pak four times. */
static void test_old_session_banks (void) {
    for (int no_select = 0; no_select < 2; no_select++) {
        start_over(1);
        CHECK(launch() == PAK_OK);
        play(0);
        uint8_t serial[24];
        pak_new_serial(serial);
        pak_image_format(own, 4, serial);
        for (int bank = 1; bank < 4; bank++) {
            memcpy(own + (bank * BANK), own, BANK);
        }
        CHECK(pak_file_save(BACKUP, own, sizeof(own)) == PAK_OK);
        make_session_old();
        sim[0].no_select = no_select;
        CHECK(finish() == PAK_OK && is_own(0) && slot_is_played(SLOT_1) && !virtual_pak_is_pending(NULL));
    }

    // An empty pak has the same in each bank too, but its banks were counted.
    start_over_with(4, 4);
    memset(sim[0].data, 0, sizeof(own));
    memset(own, 0, sizeof(own));
    CHECK(launch() == PAK_OK);
    play(0);
    make_session_old();
    CHECK(finish() == PAK_OK && is_own(0) && slot_has_banks(SLOT_1, 4) && !virtual_pak_is_pending(NULL));
}

static bool find_title (const char *game_id, char *title, size_t size) {
    snprintf(title, size, "Known game");
    return strcmp(game_id, "KNOWN") == 0;
}

static void test_list (void) {
    start_over(1);
    CHECK(launch() == PAK_OK && finish() == PAK_OK);
    directory_create("./menu/virtual_paks/ZELDA");
    write_file("./menu/virtual_paks/ZELDA/slot03.pak", "x");
    virtual_pak_entry_t *entries;
    CHECK(virtual_pak_list(&entries, find_title, NULL) == 2);
    CHECK(strcmp(entries[0].title, "A game") == 0 && strcmp(entries[0].game_id, "GAME") == 0 && entries[0].number == 1);
    CHECK(strcmp(entries[1].title, "Unknown game (ZELD)") == 0 && entries[1].number == 3);
    CHECK(virtual_pak_delete(&entries[1]));
    free(entries);

    // Older versions saved no title.
    directory_create("./menu/virtual_paks/NAGE-00-AEBE463ECC71464B");
    write_file("./menu/virtual_paks/NAGE-00-AEBE463ECC71464B/slot02.pak", "x");
    directory_create("./menu/metadata/N/A/G/E");
    write_file("./menu/metadata/N/A/G/E/metadata.ini", "[meta]\r\nname = AeroGauge\r\nauthor = ASCII\r\n");
    CHECK(virtual_pak_list(&entries, find_title, NULL) == 2);
    CHECK(strcmp(entries[1].title, "AeroGauge") == 0 && entries[1].number == 2);
    CHECK(virtual_pak_delete(&entries[1]));
    free(entries);

    // The game is gone from the card. The name of the first save tells what it was.
    directory_create("./menu/virtual_paks/KNOWN");
    write_file("./menu/virtual_paks/KNOWN/slot01.pak", "x");
    directory_create("./menu/virtual_paks/NZZE-00-0000000000000001");
    static uint8_t pak[BANK], note[PAK_NOTE_HEADER_SIZE + PAK_PAGE_SIZE], serial[24];
    pak_image_format(pak, 1, serial);
    CHECK(pak_note_header_parse("NZZE.01-ZIGZAG", note) && put_note(pak, note, sizeof(note)));
    CHECK(pak_file_save("./menu/virtual_paks/NZZE-00-0000000000000001/slot01.pak", pak, BANK) == PAK_OK);
    CHECK(virtual_pak_list(&entries, find_title, NULL) == 3);
    CHECK(strcmp(entries[1].title, "Known game") == 0 && strcmp(entries[2].title, "ZIGZAG") == 0);
    CHECK(virtual_pak_delete(&entries[1]) && virtual_pak_delete(&entries[2]));
    free(entries);
    CHECK(virtual_pak_list(&entries, find_title, NULL) == 1);
    free(entries);
}

int main (void) {
    pak_backup_init("./");
    virtual_pak_init("./");
    virtual_pak_use_folder("./menu/virtual_paks");
    directory_create("./menu/virtual_paks/GAME");
    menu.load.rom_path = path_create("./A game.z64");
    menu.load.rom_info.features.controller_pak = true;

    test_normal(1);
    test_normal(4);
    test_wiped_marker();
    test_power_cuts();
    test_other_paks();
    test_card_errors();
    test_give_up();
    test_lost_session();
    test_old_session();
    test_old_session_banks();
    test_unrelated_pak();
    test_list();
    test_file_with_four_paks();
    __sanitizer_install_malloc_and_free_hooks(note_size, note_free);
    for (int own_banks = 1; own_banks <= 4; own_banks *= 2) {
        for (int virtual_banks = 1; virtual_banks <= own_banks; virtual_banks *= 2) {
            test_banks(own_banks, virtual_banks);
        }
        test_way_back_fails(own_banks);
    }
    CHECK(count_open_files(false) == 0);
    path_free(menu.load.rom_path);
    return 0;
}
