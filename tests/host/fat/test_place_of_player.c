// A suspended game goes to the player who played, whatever happened to the list of players since then and whoever is chosen now.
// The other players keep their places in the same game.
#include "sim_card.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wall"
#include "libs/mini.c/src/mini.c"
#pragma GCC diagnostic pop

static uint8_t cart[0x20000];       // What is at STATE_CART_ADDRESS
static uint8_t rom[1024 * 1024];
#define CART_POINTER(address)   ((void *) ((address) < STATE_CART_ADDRESS ? rom + ((address) - 0x10000000) : cart + ((address) - STATE_CART_ADDRESS)))
#define memalign(alignment, size)   malloc(size)
#define MIN(a, b)               ((a) < (b) ? (a) : (b))

static uint32_t io_read (uint32_t address);
void sound_poll_if_low (void) {}
bool sector_cache_make_directory (const char *path) {
    FRESULT result = f_mkdir(path);
    return result == FR_OK || result == FR_EXIST;
}

#include "menu/path.c"
#include "utils/fs.c"
#include "utils/safe_file.c"
#include "utils/ini_file.c"
#include "utils/config_names.c"
#include "flashcart/flashcart_utils.h"

void pi_dma_read_data (void *src, void *dst, size_t length) { memcpy(dst, src, length); }
FRESULT fatfs_read_to_cart (FIL *fil, void *address, UINT size, UINT *br) { return f_read(fil, address, size, br); }

#undef io_write
#define io_write state_write
static void state_write (uint32_t address, uint32_t value);
#include "suspend/state_file.c"
#undef PATH_LENGTH

static uint32_t io_read (uint32_t address) {
    uint32_t value;
    memcpy(&value, CART_POINTER(address), sizeof(value));
    return value;
}

static void state_write (uint32_t address, uint32_t value) {
    memcpy(CART_POINTER(address), &value, sizeof(value));
}

static int get_memory_size (void) { return STATE_MEMORY_SIZE; }
#include "menu/players.c"
#define get_path    get_state_path
#include "menu/suspended_game.c"
#undef get_path

#define NOW         (1782655380)
#define PLAYERS     "sd:/menu/players/"
#define ALICE       "Alice - player K3F9Z"
#define CARL        "Carl - player 7QX2M"
#define LIST        "[players]\ncount=3\ncurrent=" ALICE "\n[1]\nname=Bob\n[2]\nname=Alice\nfolder=" ALICE "\n[3]\nname=Carl\nfolder=" CARL "\n"
#define NAME        "NSME-00-635A2BFF8B022326.state"

static const char *const folders[] = { "sd:/menu/suspended", PLAYERS ALICE "/suspended", PLAYERS CARL "/suspended" };
enum { BOB, ALICE_PLAYS, CARL_PLAYS, COUNT };

/** What the console leaves in cartridge memory. The registers have the number. */
static void suspend_game (int number, const char *places_of_player) {
    memset(cart, number, STATE_SIZE);
    memset(cart, 0, STATE_HEADER_SIZE);
    state_header_t header = { .magic = STATE_MAGIC, .version = STATE_VERSION, .purpose = STATE_IS_NEW, .size = STATE_SIZE,
        .memory_size = STATE_MEMORY_SIZE, .rom = { 0x635A2BFF, 0x8B022326, 'N', ('S' << 24) | ('M' << 16) | ('E' << 8) }, .epc = number };
    snprintf(header.origin.places, sizeof(header.origin.places), "%s", places_of_player);
    header.origin.rom_file = state_file_describe_rom(sizeof(rom));
    state_checksum_add(&header.body, (uint32_t *) (cart + STATE_HEADER_SIZE), STATE_SIZE - STATE_HEADER_SIZE);
    header.header = state_header_checksum(&header);
    memcpy(cart, &header, sizeof(header));
}

static bool is_waiting (void) {
    state_header_t header;
    return state_file_is_waiting(&header);
}

/** Returns the number of a state on the card, or 0. */
static int read_number (const char *folder, const char *name) {
    char path[200];
    state_header_t header;
    snprintf(path, sizeof(path), "%s/%s", folder, name);
    return state_file_look(path, NULL, &header) == STATE_FILE_OK ? (int) (header.epc) : 0;
}

static void write_text (const char *path, const char *text) {
    FIL file;
    UINT done;
    CHECK(f_open(&file, path + 3, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK && f_write(&file, text, strlen(text), &done) == FR_OK && f_close(&file) == FR_OK);
}

/** As the menu does at its start. */
static void start_menu (void) {
    char path[128];
    players_init("sd:/");
    players_get_path(SUSPENDED_FOLDER, path, sizeof(path));
    suspended_game_use_folder(path);
}

/** Three players, each with a place in the same game: 1, 2 and 3. */
static void prepare (void) {
    static uint8_t work[64 * 1024];
    MKFS_PARM options = { .fmt = FM_FAT | FM_SFD, .au_size = 4096, .n_fat = 2 };
    card_sectors = 5000;
    memset(card, 0, (size_t) card_sectors * SECTOR);
    remember_card();
    CHECK(f_mount(&fs, "", 0) == FR_OK && f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    turn_on();
    CHECK(f_mkdir("/menu") == FR_OK && f_mkdir("/menu/players") == FR_OK);
    CHECK(f_mkdir("/menu/players/" ALICE) == FR_OK && f_mkdir("/menu/players/" CARL) == FR_OK);
    write_text(PLAYERS ALICE "/history.ini", "");
    write_text(PLAYERS CARL "/history.ini", "");
    write_text(PLAYERS "list of players.ini", LIST);
    write_text(PLAYERS "copy of players.ini", LIST);
    for (int player = 0; player < COUNT; player++) {
        bool apart;
        suspend_game(player + 1, folders[player]);
        CHECK(suspended_game_keep(NOW, NULL, &apart) == STATE_FILE_OK && !apart && !is_waiting());
    }
}

/** Only the place of `player` may be new. */
static void check_places (int player, int number) {
    for (int i = 0; i < COUNT; i++) {
        CHECK(read_number(folders[i], NAME) == (i == player ? number : i + 1));
    }
}

static void keep_for_each (const char *list, const char *copy, const char *what) {
    for (int player = 0; player < COUNT; player++) {
        snprintf(situation, sizeof(situation), "%s, player %d", what, player);
        prepare();
        const char *const files[] = { PLAYERS "list of players.ini", PLAYERS "copy of players.ini" };
        const char *const texts[] = { list, copy };
        for (int i = 0; i < 2; i++) {
            if (texts[i]) {
                write_text(files[i], texts[i]);
            } else {
                CHECK(f_unlink(files[i] + 3) == FR_OK);
            }
        }
        start_menu();
        suspend_game(9, folders[player]);
        bool apart;
        CHECK(suspended_game_keep(NOW, NULL, &apart) == STATE_FILE_OK && !apart && !is_waiting());
        check_places(player, 9);
    }
}

static void test_lists (void) {
    keep_for_each(LIST, LIST, "whole list");
    keep_for_each("\x7F\x03 [[[ = \n\n", LIST, "damaged list");
    keep_for_each("\x7F\x03 [[[ = \n\n", "", "damaged list and copy");
    keep_for_each(NULL, NULL, "no list");
    keep_for_each("[players]\ncount=1\ncurrent=\n[1]\nname=Bob\n", "[players]\ncount=1\ncurrent=\n[1]\nname=Bob\n", "list without the others");
    // Alice and Carl have the folder of the other one
    static const char swapped[] = "[players]\ncount=3\ncurrent=" CARL "\n[1]\nname=Bob\n[2]\nname=Alice\nfolder=" CARL "\n[3]\nname=Carl\nfolder=" ALICE "\n";
    keep_for_each(swapped, swapped, "swapped folders");
}

static void test_other_current_player (void) {
    for (int player = 0; player < COUNT; player++) {
        for (int current = 0; current < COUNT; current++) {
            prepare();
            snprintf(situation, sizeof(situation), "player %d played, %d is chosen", player, current);
            start_menu();
            CHECK(players_count() == COUNT && players_select(current));
            start_menu();
            CHECK(players_current() == current && strcmp(suspended_game_get_origin(sizeof(rom)).places, folders[current]) == 0);
            suspend_game(9, folders[player]);
            bool apart;
            CHECK(suspended_game_keep(NOW, NULL, &apart) == STATE_FILE_OK && !apart);
            check_places(player, 9);
        }
    }
}

/** It gets a folder of its own, and no place of anybody is touched. */
static void test_no_folder (void) {
    static const struct { const char *places, *folder; } cases[] = {
        { PLAYERS "Dora - player AB2CD/suspended", "Dora - player AB2CD" },
        { "sd:/other/suspended", "other" },
        { "", "Unknown player" },
        // Cut short, as when reading cartridge memory fails
        { PLAYERS ALICE, ALICE },
        { "sd:/menu/susp", "susp" },
        { PLAYERS "\x01\x80?*", "____" },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        prepare();
        snprintf(situation, sizeof(situation), "no folder, case %zu", i);
        start_menu();
        suspend_game(9, cases[i].places);
        bool apart;
        CHECK(suspended_game_keep(NOW, NULL, &apart) == STATE_FILE_OK && apart && !is_waiting());
        check_places(-1, 0);
        char folder[128];
        snprintf(folder, sizeof(folder), "sd:/" SUSPENDED_APART "/%s", cases[i].folder);
        CHECK(read_number(folder, NAME) == 9);
    }
}

/** A card that can't be read is not a missing folder. */
static void test_read_errors (void) {
    bool happened = true;
    for (int step = 0; happened; step++) {
        prepare();
        snprintf(situation, sizeof(situation), "read %d fails", step);
        start_menu();
        suspend_game(9, folders[ALICE_PLAYS]);
        turn_on();
        reads = 0;
        fail_read = step;
        bool apart;
        state_file_err_t err = suspended_game_keep(NOW, NULL, &apart);
        happened = reads > step;
        fail_read = -1;
        turn_on();
        CHECK(!apart && is_waiting() == (err != STATE_FILE_OK));
        check_places(ALICE_PLAYS, read_number(folders[ALICE_PLAYS], NAME) == 9 ? 9 : 2);
        CHECK(err != STATE_FILE_OK || read_number(folders[ALICE_PLAYS], NAME) == 9);
        CHECK(suspended_game_keep(NOW, NULL, &apart) == (is_waiting() ? STATE_FILE_OK : STATE_FILE_MISSING) || err != STATE_FILE_OK);
        check_places(ALICE_PLAYS, 9);
    }
}

static const rom_info_t mario = { .check_code = 0x635A2BFF8B022326, .game_code = "NSME" };

static state_file_err_t go_on (void) {
    state_rom_file_t file = state_file_describe_rom(sizeof(rom));
    return suspended_game_load(&mario, &file, NULL);
}

/** Bob goes on from his place, on a card that fails at some moment. The menu must not start it and still offer it first. */
static void test_going_on (void) {
    int *const faults[] = { &fail_read, &fail_write, &writes_until_cut };
    for (int fault = 0; fault < 3; fault++) {
        bool happened = true;
        for (int step = 0; happened; step++) {
            prepare();
            snprintf(situation, sizeof(situation), "going on, fault %d, step %d", fault, step);
            suspended_game_use_folder(folders[BOB]);
            suspended_game_t place = suspended_game_find(&mario, NULL);
            CHECK(place.found && place.exists && !place.used);
            writes = reads = 0;
            *faults[fault] = step;
            state_file_err_t err = go_on();
            happened = fault == 0 ? reads > step : writes > step || !power;
            turn_on();
            place = suspended_game_find(&mario, NULL);
            CHECK(place.found && place.exists && (err != STATE_FILE_OK || place.used));
            CHECK(err == STATE_FILE_OK || io_read(STATE_CART_ADDRESS) != STATE_MAGIC);
        }
    }
    // The next one replaces it, and a used one still exists
    CHECK(go_on() == STATE_FILE_OK && suspended_game_find(&mario, NULL).exists);
    CHECK(f_unlink("/menu/suspended/NSME-00-635A2BFF8B022326.used") == FR_OK && !suspended_game_find(&mario, NULL).exists);
}

static void test_other_file (void) {
    prepare();
    snprintf(situation, sizeof(situation), "other ROM file");
    suspended_game_use_folder(folders[BOB]);
    rom[700000] ^= 1;
    CHECK(go_on() == STATE_FILE_ERR_OTHER_FILE && !suspended_game_find(&mario, NULL).used);
    rom[700000] ^= 1;
    CHECK(go_on() == STATE_FILE_OK && suspended_game_find(&mario, NULL).used);
}

static void test_warnings (void) {
    snprintf(situation, sizeof(situation), "warnings");
    suspended_game_t place = { .found = true };
    CHECK(suspended_game_get_warning(&place, false) == NULL);
    CHECK(strstr(suspended_game_get_warning(&place, true), "Controller Pak"));
    place.save_changed = true;
    CHECK(strstr(suspended_game_get_warning(&place, false), "newer save"));
}

int main (void) {
    test_lists();
    test_other_current_player();
    test_no_folder();
    test_read_errors();
    test_going_on();
    test_other_file();
    test_warnings();
    return 0;
}
