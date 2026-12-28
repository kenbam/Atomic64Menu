// Interrupts everything that the menu does with a Controller Pak, at each command to the pak.
//
// The rule: either the pak is as before, or the player's saves come back on a later try.
// Usage: test_pak_steps [SHARE/SHARES]. With ALL_STEPS=1 in the environment, no command is left out.
#include <sys/stat.h>
#include <unistd.h>

#include "change_from_menu.h"
#include "host.h"
#include "libdragon.h"
#include "menu/pak_backup.h"
#include "menu/virtual_pak.h"
#include "put_note.h"
#include "sim_pak.h"
#include "utils/fs.h"

#define SLOT        "./menu/virtual_paks/GAME/slot01.pak"
#define SESSION     "./menu/virtual_pak_session.ini"
#define BACKUP      "./menu/virtual_paks/_controller1_physical_backup.pak"
#define RESTORE     "./restore.pak"
#define MAX_STEPS   20000

typedef struct {
    const char *name;
    int banks;
    bool no_select;
    int named;          // banks in the ID, 0 without one
    bool id_in_each;    // the other banks have an ID of their own
} kind_t;

static const kind_t kinds[] = {
    { "1 bank", 1, false, 1 }, { "1 bank, no selection", 1, true, 1 }, { "2 banks", 2, false, 2 }, { "4 banks", 4, false, 4 },
    { "1 bank, ID of 4", 1, false, 4 }, { "1 bank, no selection, ID of 2", 1, true, 2 }, { "1 bank, no selection, ID of 4", 1, true, 4 },
    { "2 banks, ID of 4", 2, false, 4 }, { "2 banks, ID of 1", 2, false, 1 }, { "4 banks, ID of 1", 4, false, 1 }, { "4 banks, ID of 2", 4, false, 2 },
    { "2 banks, each with an ID", 2, false, 1, true }, { "4 banks, each with an ID", 4, false, 1, true },
    { "1 bank, no ID", 1, false, 0 }, { "1 bank, no selection, no ID", 1, true, 0 }, { "4 banks, no ID", 4, false, 0 },
};
#define KINDS   (int)(sizeof(kinds) / sizeof(kinds[0]))

typedef enum { LAUNCH, FINISH, DO_BACKUP, ERASE, DO_RESTORE, OPERATIONS } operation_t;
static const char *const operation_names[] = { "launch", "finish", "backup", "erase", "restore" };

typedef enum { PULLED, RESET, CUTS } cut_t;

static menu_t menu;
static sim_pak_t own;           // the pak before anything was done
static sim_pak_t played;        // with the virtual pak, after the game
static bool in_game;            // the virtual pak was started, and now a game played it
static char path[PAK_BACKUP_PATH_LENGTH];
static char context[256];
static int runs;

#define EXPECT(condition) do { if (!(condition)) { fprintf(stderr, "%s\n%s:%d: %s\n", context, __FILE__, __LINE__, #condition); failed(); } } while (0)

static int failures;
static void failed (void) {
    // MAX_FAILURES shows more than the first
    const char *max = getenv("MAX_FAILURES");
    if (++failures >= (max ? atoi(max) : 1)) {
        exit(1);
    }
}

bool rom_info_get_stable_id (const rom_info_t *rom_info, char *out, size_t out_len) {
    snprintf(out, out_len, "GAME");
    return true;
}

bool rom_info_get_stable_id_for_path (const char *file, char *out, size_t out_len) { return false; }

typedef struct { const char *path; size_t size; uint8_t data[4 * BANK]; } saved_file_t;
static saved_file_t card[] = { { .path = SESSION }, { .path = BACKUP }, { .path = SLOT } };

static void save_card (void) {
    for (int i = 0; i < 3; i++) {
        FILE *f = fopen(card[i].path, "rb");
        card[i].size = f ? fread(card[i].data, 1, sizeof(card[i].data), f) : 0;
        if (f) {
            fclose(f);
        }
    }
}

static void put_back_card (void) {
    for (int i = 0; i < 3; i++) {
        char tmp[300];
        snprintf(tmp, sizeof(tmp), "%s.tmp", card[i].path);
        remove(tmp);
        remove(card[i].path);
        if (card[i].size > 0) {
            FILE *f = fopen(card[i].path, "wb");
            CHECK(f && fwrite(card[i].data, 1, card[i].size, f) == card[i].size);
            fclose(f);
        }
    }
}

static void empty_card (void) {
    for (int i = 0; i < 3; i++) {
        card[i].size = 0;
    }
    put_back_card();
}

/** Puts an ID and a save on a bank. An empty pak would get no backup. */
static void format (uint8_t *data, int named) {
    uint8_t serial[24], label[32];
    memcpy(label, data, sizeof(label));
    pak_new_serial(serial);
    uint8_t *header = calloc(1, 4 * BANK);
    pak_image_format(header, named, serial);
    memcpy(data, header, PAK_HEADER_PAGES(named) * PAK_PAGE_SIZE);
    memcpy(data, label, sizeof(label));
    free(header);
    uint8_t note[PAK_NOTE_HEADER_SIZE + (5 * PAK_PAGE_SIZE)];
    CHECK(pak_note_header_parse("GAME.01-OWN", note));
    for (size_t i = PAK_NOTE_HEADER_SIZE; i < sizeof(note); i++) {
        note[i] = rand();
    }
    CHECK(put_note(data, note, sizeof(note)));
}

static void make_own (const kind_t *kind, bool label_is_zero) {
    sim_reset();
    sim_insert(0, kind->banks);
    sim[0].no_select = kind->no_select;
    if (kind->named > 0) {
        format(sim[0].data, kind->named);
    }
    for (int bank = 1; bank < kind->banks && kind->id_in_each; bank++) {
        format(sim[0].data + (bank * BANK), 1);
    }
    for (int bank = 0; bank < kind->banks && label_is_zero; bank++) {
        memset(sim[0].data + (bank * BANK), 0, 32);
    }
    own = sim[0];
}

/** Everything, or all but the first block of each bank, which no game uses. */
static bool is_own (bool with_label) {
    for (int bank = 0; bank < own.banks; bank++) {
        int from = with_label ? 0 : 32;
        if (memcmp(sim[0].data + (bank * BANK) + from, own.data + (bank * BANK) + from, BANK - from) != 0) {
            return false;
        }
    }
    return true;
}

/** Banks in a file with what was on the pak, or 0. */
static int banks_in_backup (void) {
    static uint8_t data[(4 * BANK) + 1];
    FILE *f = path[0] ? fopen(path, "rb") : NULL;
    size_t size = f ? fread(data, 1, sizeof(data), f) : 0;
    if (f) {
        fclose(f);
    }
    if (size == 0 || size % BANK != 0 || size / BANK > (size_t)own.banks) {
        return 0;
    }
    for (size_t bank = 0; bank < size / BANK; bank++) {
        if (memcmp(data + (bank * BANK) + 32, own.data + (bank * BANK) + 32, BANK - 32) != 0) {
            return 0;
        }
    }
    return size / BANK;
}

/** The banks that the ID names, or without one all of them */
static int banks_to_save (const kind_t *kind) {
    return kind->named > 0 && kind->named < kind->banks ? kind->named : kind->banks;
}

static bool is_backed_up (void) {
    int banks = banks_in_backup();
    return banks > 0 && memcmp(sim[0].data + (banks * BANK), own.data + (banks * BANK), (own.banks - banks) * BANK) == 0;
}

static void play (void) {
    uint8_t note[PAK_NOTE_HEADER_SIZE + (3 * PAK_PAGE_SIZE)];
    CHECK(pak_note_header_parse("GAME.01-SAVE", note));
    for (size_t i = PAK_NOTE_HEADER_SIZE; i < sizeof(note); i++) {
        note[i] = rand();
    }
    CHECK(put_note(sim[0].data, note, sizeof(note)));
    in_game = true;
}

static pak_err_t run (operation_t operation) {
    pak_change_t change = { .type = PAK_CHANGE_ERASE, .reason = "before erase" };
    path[0] = '\0';
    switch (operation) {
        case LAUNCH: return virtual_pak_prepare_launch(&menu, NULL);
        case FINISH: return virtual_pak_finish(0, NULL);
        case DO_BACKUP: return pak_backup_create(0, 0, path, NULL);
        case DO_RESTORE: change = (pak_change_t) { .type = PAK_CHANGE_REPLACE, .path = RESTORE, .banks = 1, .reason = "before restore" }; break;
        default: break;
    }
    return change_from_menu(0, &change, 0, path, NULL);
}

static uint16_t steps[MAX_STEPS];
static int step_count;
static void log_step (int port, uint16_t address, bool write) {
    CHECK(step_count < MAX_STEPS);
    steps[step_count++] = address | write;
}

static void pull_out (void) {
    sim[0].type = JOYPAD_ACCESSORY_TYPE_NONE;
    sim[0].bank = 0;
}
static void press_reset (void) { sim_reset_pressed = true; }

/** The state before an operation. The menu has just started. */
static void prepare (const sim_pak_t *pak, int bank) {
    sim_reset();
    virtual_pak_init("./");
    sim[0] = *pak;
    sim[0].bank = bank;
    sim[0].switches = 0;
    put_back_card();
}

/** What the player does after something went wrong: the menu starts again, and the pak is in. */
static void check_afterwards (operation_t operation, bool exact) {
    sim[0].type = JOYPAD_ACCESSORY_TYPE_CONTROLLER_PAK;
    sim_action_at = -1;
    for (int i = 0; i < 2 && virtual_pak_is_pending(NULL); i++) {
        sim_restart();
        virtual_pak_init("./");
        virtual_pak_finish(0, NULL);
    }
    EXPECT(!virtual_pak_is_pending(NULL));
    if (operation == ERASE || operation == DO_RESTORE) {
        EXPECT(is_own(exact) || is_backed_up());
    } else {
        EXPECT(is_own(exact));
    }
    if (in_game) {
        uint8_t slot[BANK];
        FILE *f = fopen(SLOT, "rb");
        EXPECT(f && fread(slot, 1, BANK, f) == BANK && memcmp(slot + 32, played.data + 32, BANK - 32) == 0);
        if (f) {
            fclose(f);
        }
    }
}

/** Steps around which the first block or the bank changes, those at both ends, and some of the others. */
static bool is_tested (int step, bool all) {
    if (all || step < 40 || step >= step_count - 40 || step % 97 == 0) {
        return true;
    }
    for (int i = step - 2; i <= step + 2; i++) {
        uint16_t address = steps[i] & 0xFFE0;
        if ((steps[i] & 1) && (address == 0 || address == 0x8000)) {
            return true;
        }
    }
    return false;
}

static void test (const kind_t *kind, const sim_pak_t *pak, int bank, operation_t operation, bool marked, bool all) {
    char name[160];
    snprintf(name, sizeof(name), "%s%s, bank %d selected, %s", kind->name, marked ? ", virtual pak on it" : "", bank, operation_names[operation]);
    snprintf(context, sizeof(context), "%s", name);
    prepare(pak, bank);
    step_count = 0;
    sim_log = log_step;
    pak_err_t err = run(operation);
    sim_log = NULL;
    // The menu showed another bank only if that one has an ID. Without one, the first bank gets selected.
    bool showed_other = !marked && bank > 0 && kind->id_in_each && operation >= DO_BACKUP;
    EXPECT((err == PAK_ERR_CHANGED) == showed_other);
    if (operation == LAUNCH) {
        // It only starts on a pak that is as large as it says.
        EXPECT(err == (kind->named > kind->banks ? PAK_ERR_WRONG_SIZE : PAK_OK));
        if (err != PAK_OK) {
            EXPECT(!virtual_pak_is_pending(NULL) && is_own(true));
        }
    } else if (operation == FINISH) {
        EXPECT(err == PAK_OK);
    } else if (marked) {
        EXPECT(err == PAK_ERR_IN_USE && memcmp(sim[0].data, pak->data, own.banks * BANK) == 0);
    } else if (err == PAK_ERR_CHANGED) {
        // The next time it shows the first bank.
        EXPECT(is_own(true));
        EXPECT(run(operation) == PAK_OK && (operation == DO_BACKUP ? banks_in_backup() == banks_to_save(kind) && is_own(true) : is_backed_up()));
    } else if (operation == DO_BACKUP) {
        EXPECT(is_own(true) && (err == PAK_OK ? banks_in_backup() == banks_to_save(kind) : err == PAK_ERR_WRONG_SIZE && !path[0] && kind->named > kind->banks));
    } else {
        EXPECT(err == PAK_OK ? is_backed_up() : err == PAK_ERR_WRONG_SIZE && is_own(true));
    }
    check_afterwards(operation, err != PAK_OK || operation == LAUNCH || operation == FINISH || operation == DO_BACKUP);

    int count = step_count;
    for (int step = 0; step < count; step++) {
        if (!is_tested(step, all)) {
            continue;
        }
        for (cut_t cut = 0; cut < CUTS; cut++) {
            snprintf(context, sizeof(context), "%s, %s at command %d of %d", name, cut == PULLED ? "pulled out" : "RESET", step, count);
            prepare(pak, bank);
            sim_action = cut == PULLED ? pull_out : press_reset;
            sim_action_at = step;
            pak_err_t cut_err = run(operation);
            EXPECT(operation != DO_BACKUP || cut_err != PAK_OK || banks_in_backup() == banks_to_save(kind));
            EXPECT(cut == PULLED || bank > 0 || sim[0].bank == 0);
            // Half a second is left after RESET, enough to put the first block back
            check_afterwards(operation, cut == RESET);
            runs++;
        }
    }
}

int main (int argc, char **argv) {
    int share = 0, shares = 1;
    if (argc > 1) {
        CHECK(sscanf(argv[1], "%d/%d", &share, &shares) == 2);
    }
    bool all = getenv("ALL_STEPS") != NULL;
    srand(1);
    pak_backup_init("./");
    virtual_pak_init("./");
    virtual_pak_use_folder("./menu/virtual_paks");
    menu.load.rom_path = path_create("./game.z64");
    menu.load.rom_info.features.controller_pak = true;
    menu.load.rom_info.settings.virtual_pak_enabled = true;
    menu.load.rom_info.settings.virtual_pak_slot = 1;
    CHECK(!directory_create("./menu/virtual_paks/GAME") && !directory_create("./menu/pak_backups"));

    static uint8_t small[BANK];
    format(small, 1);
    CHECK(pak_file_save(RESTORE, small, sizeof(small)) == PAK_OK);

    int part = 0;
    for (int i = 0; i < KINDS; i++) {
        const kind_t *kind = &kinds[i];
        for (int zero = 0; zero < 2; zero++) {
            for (int bank = 0; bank < kind->banks; bank++) {
                for (operation_t operation = 0; operation < OPERATIONS; operation++) {
                    if (part++ % shares != share) {
                        continue;
                    }
                    make_own(kind, zero);
                    in_game = false;
                    empty_card();
                    sim_pak_t before = own;
                    if (operation != FINISH) {
                        test(kind, &before, bank, operation, false, all);
                    }
                    if (operation == LAUNCH) {
                        continue;
                    }
                    // The same with a virtual pak on it
                    prepare(&before, 0);
                    snprintf(context, sizeof(context), "%s, launch", kind->name);
                    if (run(LAUNCH) != PAK_OK) {
                        continue;
                    }
                    play();
                    played = sim[0];
                    save_card();
                    test(kind, &played, bank, operation, true, all);
                }
            }
        }
    }
    printf("%d of %d parts, %d interrupted\n", (part + shares - 1 - share) / shares, part, runs);
    return failures > 0;
}
