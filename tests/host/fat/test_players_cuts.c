// Adds, chooses, renames, removes and brings back players on FatFs itself, on a card in memory. Power goes off after every
// single sector that is written, and reads and writes fail. After each of them every file of every player is compared.
#define _DIRENT_H       // Its DIR is not the one of FatFs
#include "sim_card.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wall"
#include "libs/mini.c/src/mini.c"
#pragma GCC diagnostic pop

#define VIEWS_H__       // Only for one function, and it needs all of the drawing
#include "menu/menu_state.h"
void view_load_rom_forget (menu_t *menu) {}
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
#include "menu/game_type.c"
#include "menu/save_retry.c"
#include "menu/players.c"
#define load_failed     history_load_failed
#define retry           history_retry
#include "menu/bookkeeping.c"
#undef load_failed
#undef retry
#define load            waiting_load
#define save            waiting_save
#define find            waiting_find
#define count           waiting_count
#define file_path       waiting_file_path
#define sessions        waiting_sessions
#include "menu/playtime_waiting.c"
#undef load
#undef save
#undef find
#undef count
#undef file_path
#undef sessions
#include "menu/time_text.c"
static time_t now_s;
#define time(x)         (now_s)
#include "menu/playtime_months.c"
#include "menu/playtime.c"
#undef time
#include "menu/player_start.c"
#include "menu/save_path.c"
#define write_copy      write_save_copy
#include "menu/save_copy.c"

/* What the flashcart and the other modules do */

static uint32_t tracker[4];     // active, game, seconds
static bool save_open;
static reset_type_t reset;

flashcart_err_t flashcart_get_setting_u32 (uint32_t id, uint32_t *value) { *value = tracker[id]; return FLASHCART_OK; }
flashcart_err_t flashcart_set_setting_u32 (uint32_t id, uint32_t value) { tracker[id] = value; return FLASHCART_OK; }
bool flashcart_save_is_open (void) { return save_open; }
reset_type_t sys_reset_type (void) { return reset; }
static uint64_t ticks = 1;
uint64_t get_ticks_us (void) { return ticks += 2000; }
static char history_folder[128], pak_folder[128];
void save_history_use_folder (const char *path) { snprintf(history_folder, sizeof(history_folder), "%s", path); }
void virtual_pak_use_folder (const char *path) { snprintf(pak_folder, sizeof(pak_folder), "%s", path); }
bool rom_info_get_stable_id_for_path (const char *path, char *out, size_t size) { snprintf(out, size, "ID %s", strrchr(path, '/') + 1); return true; }
bool rom_info_get_stable_id_for_path_cached (const char *path, char *out, size_t size) { return rom_info_get_stable_id_for_path(path, out, size); }

static char unused_save_of[128];
static int unused_save_player;
void cart_load_remove_unused_emulator_save (menu_t *menu, path_t *game) {
    CHECK(!save_open);
    snprintf(unused_save_of, sizeof(unused_save_of), "%s", path_get(game));
    unused_save_player = players_current();
}

/* The tests */

#define GAME        "sd:/N64/A game.z64"
#define OTHER_GAME  "sd:/N64/Other game.z64"
#define NOW         (1782655380)

static menu_t menu = { .storage_prefix = "sd:/", .current_time = NOW };
static int faults_tried;

static void start_menu (void) {
    playtime_free(&menu.playtime);
    player_start_init(&menu);
    menu.playtime.dirty = false;
}

static void put_file (const char *path, const char *text) {
    char folder[256];
    snprintf(folder, sizeof(folder), "%.*s", (int)(strrchr(path, '/') - path), path);
    CHECK(!directory_create(folder));
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(text, 1, strlen(text), f) == strlen(text) && fclose(f) == 0);
}

/* Every file on the card */

typedef struct { char path[200]; uint64_t hash; } card_file_t;
typedef struct { card_file_t entries[200]; int count; } snapshot_t;

static void walk (snapshot_t *all, const char *folder) {
    DIR dir;
    FILINFO info;
    CHECK(f_opendir(&dir, folder[0] ? folder : "/") == FR_OK);
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0]) {
        char path[200];
        CHECK(snprintf(path, sizeof(path), "%.90s/%.100s", folder, info.fname) < (int)sizeof(path));
        if (info.fattrib & AM_DIR) {
            walk(all, path);
            continue;
        }
        static uint8_t data[256 * 1024];
        FIL file;
        UINT size;
        CHECK(f_open(&file, path, FA_READ) == FR_OK && f_read(&file, data, sizeof(data), &size) == FR_OK && size == info.fsize);
        f_close(&file);
        CHECK(all->count < 200);
        card_file_t *entry = &all->entries[all->count++];
        strcpy(entry->path, path);
        entry->hash = 0xCBF29CE484222325 ^ size;
        for (UINT i = 0; i < size; i++) {
            entry->hash = (entry->hash ^ data[i]) * 0x100000001B3;
        }
    }
    f_closedir(&dir);
}

static snapshot_t *take_snapshot (void) {
    snapshot_t *all = calloc(1, sizeof(snapshot_t));
    walk(all, "");
    return all;
}

/** Only the list of the players can change, and `created` can come. */
static void check_files (const snapshot_t *before, const char *created) {
    snapshot_t *after = take_snapshot();
    for (int i = 0; i < before->count; i++) {
        const card_file_t *entry = &before->entries[i];
        bool found = strstr(entry->path, " of players.ini") != NULL;
        for (int j = 0; j < after->count && !found; j++) {
            found = strcmp(after->entries[j].path, entry->path) == 0 && after->entries[j].hash == entry->hash;
        }
        if (!found) {
            fprintf(stderr, "%s was changed or is gone\n", entry->path);
        }
        CHECK(found);
    }
    for (int i = 0; i < after->count; i++) {
        const char *path = after->entries[i].path;
        // A cut while the replacement is renamed can leave it with its short name, which nobody reads.
        bool known = strstr(path, " of players.ini") || strstr(path, "/menu/players/COPYOF~") || strstr(path, "/menu/players/LISTOF~") || (created && strstr(path, created));
        for (int j = 0; j < before->count && !known; j++) {
            known = strcmp(before->entries[j].path, path) == 0;
        }
        if (!known) {
            fprintf(stderr, "%s is new\n", path);
        }
        CHECK(known);
    }
    free(after);
}

/* The list */

static bool same_list (const list_t *a, const list_t *b) {
    if (a->count != b->count || a->current != b->current || a->asks != b->asks) {
        return false;
    }
    for (int i = 0; i < a->count; i++) {
        // The code in a new folder is random.
        if (strcmp(a->players[i].name, b->players[i].name) || a->players[i].color != b->players[i].color
            || strncmp(a->players[i].folder, b->players[i].folder, strlen(a->players[i].folder) > 5 ? strlen(a->players[i].folder) - 5 : 0)) {
            return false;
        }
    }
    return true;
}

static player_t gone;       // The one that was removed

static bool add (void) { return players_add("Zoe", NULL); }
static bool add_and_name (void) { return players_add("Zoe", "Tom"); }
static bool choose_next (void) { return player_choose(&menu, 1) == NULL; }
static bool choose_first (void) { return player_choose(&menu, 0) == NULL; }
static bool rename_one (void) { return players_rename(1, "Suzanne"); }
static bool recolor (void) { return players_set_color(0, 5); }
static bool stop_asking (void) { return players_set_asks(false); }
static bool remove_one (void) { return players_remove(1); }
static bool bring_back (void) { return players_bring_back(&gone); }

enum { CUT, FAILED_WRITE, FAILED_READ, FAULTS };

static void set_fault (int fault, int step) {
    int *when[] = { &writes_until_cut, &fail_write, &fail_read };
    writes = reads = 0;
    *when[fault] = step;
}

/** Let each step of an action fail. Then everybody still has everything, and the list is the old or the new one. */
static void try_everything (const char *what, bool (*action) (void), const char *created) {
    snapshot_t *before = take_snapshot();
    turn_on();
    start_menu();
    CHECK(players_get_state() == PLAYERS_OK);
    list_t old_list = list;
    remember_card();
    CHECK(action());
    list_t new_list = list;
    CHECK(!same_list(&old_list, &new_list));
    start_menu();
    CHECK(players_get_state() == PLAYERS_OK && same_list(&list, &new_list));
    check_files(before, created);
    restore_card();
    for (int fault = 0; fault < FAULTS; fault++) {
        for (int step = 0;; step++) {
            snprintf(situation, sizeof(situation), "%s, fault %d, step %d", what, fault, step);
            turn_on();
            start_menu();
            CHECK(same_list(&list, &old_list));
            set_fault(fault, step);
            bool ok = action();
            bool happened = !power || (fault == FAILED_READ ? reads : writes) > step;
            faults_tried++;
            CHECK(happened || ok);
            CHECK(same_list(&list, ok ? &new_list : &old_list));
            // The menu stays on and a game starts: then the card has to know who it is.
            bool settled = power && players_is_settled();
            int current = list.current;

            turn_on();
            check_files(before, created);
            start_menu();
            CHECK(players_get_state() == PLAYERS_OK);
            CHECK(same_list(&list, &new_list) || (!ok && same_list(&list, &old_list)));
            CHECK(!settled || list.current == current);
            // It can be done again.
            if (!ok && same_list(&list, &old_list)) {
                CHECK(action());
            }
            check_files(before, created);
            restore_card();
            if (!happened) {
                break;
            }
        }
    }
    turn_on();
    snprintf(situation, sizeof(situation), "%s", what);
    start_menu();
    CHECK(action());
    remember_card();
    free(before);
}

/** The menu starts while the card fails. It may not take one player for another, or lose anything. */
static void test_failing_start (void) {
    snapshot_t *before = take_snapshot();
    turn_on();
    start_menu();
    list_t right = list;
    remember_card();
    for (int length = 1; length < 4; length++) {
        for (int step = 0;; step++) {
            snprintf(situation, sizeof(situation), "start, %d errors from %d", length, step);
            turn_on();
            commands = 0;
            outage_start = step;
            outage_end = step + length;
            start_menu();
            bool happened = commands > step;
            faults_tried++;
            CHECK(players_get_state() != PLAYERS_OK || same_list(&list, &right));
            CHECK(players_get_state() == PLAYERS_OK || player_get_problem() || player_start_needs_question(&menu));
            turn_on();
            check_files(before, NULL);
            start_menu();
            CHECK(players_get_state() == PLAYERS_OK && same_list(&list, &right));
            restore_card();
            if (!happened) {
                break;
            }
        }
    }
    turn_on();
    free(before);
}

static void give_files (int player, const char *text) {
    path_t *game = path_create(GAME);
    path_t *save = save_path_create(game, "sav", true, players_get(player)->folder);
    CHECK(save_path_create_folder(save, game));
    put_file(path_get(save), text);
    path_free(save);
    path_free(game);
    CHECK(player_choose(&menu, player) == NULL);
    char path[256];
    snprintf(path, sizeof(path), "%s/GAME/001 no date K3F9ZQ.sav", history_folder);
    put_file(path, text);
    snprintf(path, sizeof(path), "%s/GAME/2.pak", pak_folder);
    put_file(path, text);
    bookkeeping_save(&menu.bookkeeping);
    playtime_mark_played(&menu.playtime, GAME, NOW);
    CHECK(playtime_save(&menu.playtime));
}

/** Somebody can write a longer name into the list on a PC. */
static void test_names (void) {
    static const struct { const char *name, *shown; } names[] = {
        { "Alice", "Alice" }, { "  Alice  ", "Alice" },
        { "123456789012345678901234567890123456789", "123456789012345678901234567890123456789" },
        { "1234567890123456789012345678901234567890", "123456789012345678901234567890123456789" },
        { "12345678901234567890123456789012345678é", "12345678901234567890123456789012345678" },
        { " 1234567890123456789012345678901234567é", "1234567890123456789012345678901234567é" },
        { "123456789012345678901234567890123456€€", "123456789012345678901234567890123456€" },
        { "1234567890123456789012345678901234567€", "1234567890123456789012345678901234567" },
        { "éééééééééééééééééééééééé", "ééééééééééééééééééé" },
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        char name[PLAYER_NAME_LENGTH];
        snprintf(situation, sizeof(situation), "the name %.60s", names[i].name);
        clean_name(names[i].name, name);
        CHECK(strcmp(name, names[i].shown) == 0);
    }
}

static void test_same_name (void) {
    snprintf(situation, sizeof(situation), "the same name");
    turn_on();
    start_menu();
    CHECK(players_add("Alice", "Tom"));
    player_t first = *players_get(1);
    CHECK(players_remove(1) && players_add("alice", NULL));
    player_t second = *players_get(1);
    CHECK(players_bring_back(&first) && strcmp(players_get(2)->name, "Alice 2") == 0 && strcmp(players_get(2)->folder, first.folder) == 0);
    CHECK(players_remove(1) && players_bring_back(&second) && strcmp(players_get(2)->name, "alice") == 0);
    CHECK(players_remove(1) && players_rename(1, "Alice") && players_add("Alice 2", NULL));
    CHECK(players_bring_back(&first) && strcmp(players_get(3)->name, "Alice 3") == 0);
    start_menu();
    CHECK(list.count == 4 && strcmp(players_get(3)->name, "Alice 3") == 0 && strcmp(players_get(3)->folder, first.folder) == 0);

    CHECK(players_add("Christabelle", NULL));
    first = *players_get(4);
    CHECK(players_remove(4) && players_add("Christabelle", NULL) && players_bring_back(&first));
    CHECK(strcmp(players_get(5)->name, "Christabel 2") == 0);
}

static void break_list (const char *path) {
    put_file(path, "[players]\ncount=3\ncur");
}

static void test_damaged_list (void) {
    turn_on();
    start_menu();
    snapshot_t *before = take_snapshot();
    int count = list.count;
    CHECK(count >= 3);

    snprintf(situation, sizeof(situation), "damaged list");
    break_list("sd:/menu/players/list of players.ini");
    start_menu();
    CHECK(players_get_state() == PLAYERS_FROM_COPY && list.count == count && player_start_needs_question(&menu) && player_get_problem());
    CHECK(player_choose(&menu, 1) == NULL && !player_get_problem() && !player_start_needs_question(&menu));
    start_menu();
    CHECK(players_get_state() == PLAYERS_OK && list.count == count && list.current == 1);

    snprintf(situation, sizeof(situation), "damaged list and copy");
    break_list("sd:/menu/players/list of players.ini");
    break_list("sd:/menu/players/copy of players.ini");
    snapshot_t *damaged = take_snapshot();
    start_menu();
    CHECK(players_get_state() == PLAYERS_FROM_FOLDERS && list.count >= 3 && player_start_needs_question(&menu) && player_get_problem());
    // Nothing is written before somebody answers.
    snapshot_t *after = take_snapshot();
    CHECK(damaged->count == after->count && memcmp(damaged, after, sizeof(snapshot_t)) == 0);
    int player = 1;
    while (player < list.count && strcmp(list.players[player].name, "Tom")) {
        player++;
    }
    CHECK(player < list.count && player_choose(&menu, player) == NULL && !player_get_problem());
    start_menu();
    CHECK(players_get_state() == PLAYERS_OK && strcmp(players_get(players_current())->name, "Tom") == 0);
    check_files(before, NULL);

    snprintf(situation, sizeof(situation), "dead card");
    turn_on();
    commands = outage_start = 0;
    outage_end = 1000000;
    start_menu();
    CHECK(players_get_state() == PLAYERS_UNREADABLE && player_get_problem() && !player_start_needs_question(&menu));
    turn_on();
    check_files(before, NULL);
    CHECK(player_choose(&menu, 1) && !players_add("Zoe", NULL) && !players_remove(1));
    check_files(before, NULL);
    free(before);
    free(damaged);
    free(after);
    turn_on();
    start_menu();
    remember_card();
}

/** The save file is only looked at after an emulated game, for the player who played it. */
static void test_unused_save (void) {
    snprintf(situation, sizeof(situation), "unused save");
    turn_on();
    start_menu();
    CHECK(player_choose(&menu, 1) == NULL);
    path_t *games[] = { path_create("sd:/A game.sms"), path_create(GAME) };
    for (int i = 0; i < 2; i++) {
        bookkeeping_history_add(&menu.bookkeeping, games[i], NULL, i ? BOOKKEEPING_TYPE_ROM : BOOKKEEPING_TYPE_EMULATED);
        CHECK(bookkeeping_flush(&menu.bookkeeping));
        unused_save_of[0] = '\0';
        start_menu();
        CHECK(strcmp(unused_save_of, i ? "" : "sd:/A game.sms") == 0 && (i || unused_save_player == 1));
        path_free(games[i]);
    }
    CHECK(player_choose(&menu, 0) == NULL);
}

/** Two players, one game, and the time that the flashcart counted. */
static void test_time (void) {
    snprintf(situation, sizeof(situation), "time");
    turn_on();
    start_menu();
    CHECK(player_choose(&menu, 1) == NULL);
    uint64_t total = playtime_get(&menu.playtime, GAME)->total_seconds;
    playtime_start_session(&menu.playtime, GAME, NOW);
    tracker[3] = 100;
    start_menu();       // The menu again, after the game
    reset = RESET_WARM;
    CHECK(menu.after_game && menu.after_game_seconds == 100 && !player_start_needs_question(&menu));
    CHECK(playtime_get(&menu.playtime, GAME)->total_seconds == total + 100);
    CHECK(player_choose(&menu, 0) == NULL);
    CHECK(!menu.after_game && playtime_get(&menu.playtime, GAME)->total_seconds == 0);

    // Somebody turned the console off after the game. The time is for who played, and the menu asks.
    playtime_start_session(&menu.playtime, GAME, NOW);
    tracker[3] = 50;
    reset = RESET_COLD;
    start_menu();
    CHECK(playtime_get(&menu.playtime, GAME)->total_seconds == 50 && player_start_needs_question(&menu));
    CHECK(player_choose(&menu, 1) == NULL && playtime_get(&menu.playtime, GAME)->total_seconds == total + 100);

    // The list was lost while a game ran. Its time waits for whoever it belongs to.
    playtime_start_session(&menu.playtime, GAME, NOW);
    tracker[3] = 7;
    break_list("sd:/menu/players/list of players.ini");
    start_menu();
    CHECK(players_current() == 0 && playtime_get(&menu.playtime, GAME)->total_seconds == 50 && player_start_needs_question(&menu));
    CHECK(player_choose(&menu, 1) == NULL && playtime_get(&menu.playtime, GAME)->total_seconds == total + 107);

    // An older menu started a game while the second player was the last one.
    CHECK(player_choose(&menu, 0) == NULL);
    for (unsigned starts = 1; starts <= 2; starts++) {
        playtime_start_session(&menu.playtime, GAME, NOW);
        CHECK(players_select(1));
        tracker[3] = 13;
        for (unsigned i = 0; i < starts; i++) {
            start_menu();
            CHECK(players_current() == 1 && !menu.after_game && menu.after_game_seconds == 0 && player_start_needs_question(&menu));
            CHECK(playtime_get(&menu.playtime, GAME)->total_seconds == total + 107 + (starts - 1) * 3);
        }
        CHECK(player_choose(&menu, 1) == NULL);
        playtime_start_session(&menu.playtime, GAME, NOW);
        tracker[3] = 3;
        start_menu();
        CHECK(menu.after_game && menu.after_game_seconds == 3 && playtime_get(&menu.playtime, GAME)->total_seconds == total + 107 + starts * 3);
        CHECK(player_choose(&menu, 0) == NULL && playtime_get(&menu.playtime, GAME)->total_seconds == 50 + starts * 13);
    }
    CHECK(player_choose(&menu, 1) == NULL);

    // Nobody has this game. The time stays in the flashcart.
    tracker[2] = 12345;
    tracker[3] = 9;
    start_menu();
    CHECK(players_current() == 1 && tracker[2] == 12345 && tracker[3] == 9);
    CHECK(playtime_get(&menu.playtime, GAME)->total_seconds == total + 113);
    memset(tracker, 0, sizeof(tracker));

    save_open = true;
    CHECK(player_choose(&menu, 0) && players_current() == 1 && player_choose(&menu, 1) == NULL);
    save_open = false;

    // Without the question it is always the first one.
    CHECK(players_set_asks(false));
    start_menu();
    CHECK(!player_start_needs_question(&menu) && players_current() == 0 && player_is_chosen());
    CHECK(players_set_asks(true));
}

/* The time per month */

typedef struct { uint32_t starts; uint64_t seconds; } played_t;
static played_t played[2][2];       // Player, game

static const char *const games[] = { GAME, OTHER_GAME };
static bool may_be_damaged;         // The folder, see below
static int damaged_folders;

static void turn_off (void) {
    power = false;
    playtime_free(&menu.playtime);
}

static void turn_on_menu (void) {
    turn_off();
    turn_on();
    menu.current_time = now_s;
    start_menu();
}

static void poll (int count) {
    playtime_poll(&menu.playtime, false);
    ticks += 2 * MONTHS_WAIT_US;
    for (int i = 0; i < count; i++) {
        playtime_poll(&menu.playtime, false);
    }
}

/** The menu is there again after a game. */
static void play (int player, int game, uint32_t seconds) {
    menu.current_time = now_s;
    playtime_start_session(&menu.playtime, games[game], now_s);
    tracker[3] = seconds;
    now_s += seconds + 10;
    played[player][game].starts++;
    played[player][game].seconds += seconds;
    turn_off();
    turn_on();
    menu.current_time = now_s;
}

/** Everything that was played is there once, and with the right player. */
static void check_months (void) {
    for (int turn = 0; turn < 4; turn++) {
        int player = turn & 1;
        CHECK(player_choose(&menu, player) == NULL);
        poll(300);
        CHECK(!months_are_due && job.next == IDLE);
        bool is_damaged = safe_file_check(months_path, NULL, NULL) == FILE_ERROR;
        played_t found[2] = { 0 };
        if (is_damaged) {
            // A cut or an error can leave half an entry on exFAT, if the entry lies in two sectors. The sessions wait in playtime.ini.
            CHECK(may_be_damaged);
            damaged_folders++;
            for (int game = 0; game < 2; game++) {
                const playtime_entry_t *entry = playtime_get(&menu.playtime, games[game]);
                CHECK((entry ? entry->total_seconds : 0) == played[player][game].seconds);
            }
            continue;
        }
        FILE *f = fopen(months_path, "rb");
        CHECK(f);
        char line[256];
        for (int i = 0; fgets(line, sizeof(line), f); i++) {
            char month[8], id[40];
            uint32_t starts;
            uint64_t seconds;
            if (i == 0) {
                CHECK(strncmp(line, COUNTED, strlen(COUNTED)) == 0);
                continue;
            }
            CHECK(sscanf(line, "%7s %" SCNu32 " %" SCNu64 " ID %39[^\n]", month, &starts, &seconds, id) == 4);
            int game = strcmp(id, "Other game.z64") == 0;
            CHECK(game || strcmp(id, "A game.z64") == 0);
            found[game].starts += starts;
            found[game].seconds += seconds;
        }
        fclose(f);
        for (int game = 0; game < 2; game++) {
            const playtime_entry_t *entry = playtime_get(&menu.playtime, games[game]);
            uint64_t total = entry ? entry->total_seconds : 0;
            if (total != played[player][game].seconds || found[game].seconds != total || found[game].starts != played[player][game].starts) {
                fprintf(stderr, "player %d, game %d: %u starts, %lu s. The list has %lu s, the months %u starts, %lu s.\n", player, game,
                    played[player][game].starts, played[player][game].seconds, total, found[game].starts, found[game].seconds);
            }
            CHECK(total == played[player][game].seconds && found[game].seconds == total && found[game].starts == played[player][game].starts);
        }
    }
}

/** The player changes after `polls` frames with the file of the months, while the card fails at `step`. Returns false if it was too late to matter. */
static bool change_while_writing (int polls, int fault, int step, bool from_start) {
    played_t before[2][2];
    uint32_t old_tracker[4];
    time_t old_now = now_s;
    memcpy(before, played, sizeof(played));
    memcpy(old_tracker, tracker, sizeof(tracker));
    snprintf(situation, sizeof(situation), "months, %d polls, fault %d, step %d%s", polls, fault, step, from_start ? ", from the start" : "");

    turn_on();
    if (from_start) {
        set_fault(fault, step);
    }
    menu.current_time = now_s;
    start_menu();
    poll(polls);
    if (!from_start && step >= 0) {
        set_fault(fault, step);
    }
    bool ok = player_choose(&menu, 1) == NULL;
    may_be_damaged = step >= 0 && fs.fs_type == FS_EXFAT;
    bool happened = step >= 0 && (!power || (fault == FAILED_READ ? reads : writes) > step);
    faults_tried++;
    CHECK(ok || happened);
    if (ok && power && !playtime_is_unreadable()) {
        CHECK(players_current() == 1);
        writes_until_cut = fail_write = fail_read = -1;
        poll(polls);
        play(1, 0, 70);         // The same game, so the flashcart forgets the one before
        start_menu();
        CHECK(menu.after_game_seconds == 70);
    } else {
        turn_on_menu();
    }
    check_months();
    may_be_damaged = false;

    restore_card();
    memcpy(played, before, sizeof(played));
    memcpy(tracker, old_tracker, sizeof(tracker));
    now_s = old_now;
    turn_off();
    return happened;
}

static uint64_t get_seconds (int game) {
    const playtime_entry_t *entry = playtime_get(&menu.playtime, games[game]);
    return entry ? entry->total_seconds : 0;
}

/** The card fails while the menu starts after a game of either player. Then the second one goes on and plays. No time is lost. */
static void test_time_after_errors (void) {
    now_s = NOW;
    memset(tracker, 0, sizeof(tracker));
    reset = RESET_COLD;
    turn_on_menu();
    CHECK(players_add("Alice", "Tom"));
    for (int i = 0; i < 2; i++) {
        CHECK(player_choose(&menu, i) == NULL);
        playtime_start_session(&menu.playtime, GAME, now_s);
        tracker[3] = 100;
        start_menu();
    }
    for (int way = 0; way < 4; way++) {
        int player = way & 1;       // Who played
        bool warm = way & 2;        // Without the question
        turn_on();
        reset = RESET_COLD;
        start_menu();
        uint64_t before[2];
        for (int i = 0; i < 2; i++) {
            CHECK(player_choose(&menu, i) == NULL);
            before[i] = get_seconds(0);
        }
        CHECK(before[0] >= 100 && before[1] >= 100);
        CHECK(player_choose(&menu, player) == NULL && players_set_asks(!warm));
        playtime_start_session(&menu.playtime, GAME, now_s);
        CHECK(players_select(1));
        uint32_t old_tracker[4];
        remember_card();
        tracker[3] = 13;
        memcpy(old_tracker, tracker, sizeof(tracker));
        for (int length = 1; length <= 3; length += 2) {
            for (int step = 0, more = 1; more; step++) {
                snprintf(situation, sizeof(situation), "time, player %d, %s, %d errors from %d", player, warm ? "warm" : "cold", length, step);
                turn_on();
                reset = warm ? RESET_WARM : RESET_COLD;
                commands = 0;
                outage_start = step;
                outage_end = step + length;
                playtime_free(&menu.playtime);
                player_start_init(&menu);
                more = commands > step;
                faults_tried++;
                if (warm && !player_start_needs_question(&menu) && players_current() == 1) {
                    CHECK(player_is_chosen());
                } else {
                    const char *problem = player_choose(&menu, 1);
                    // Somebody tries again, or turns the console off and on.
                    problem = problem ? player_choose(&menu, 1) : NULL;
                    if (problem) {
                        turn_on();
                        start_menu();
                        CHECK(player_choose(&menu, 1) == NULL);
                    }
                }
                playtime_start_session(&menu.playtime, GAME, now_s);
                CHECK(tracker[1] == 1);
                tracker[3] = 3;
                turn_on();
                start_menu();
                for (int i = 0; i < 4; i++) {
                    CHECK(player_choose(&menu, i & 1) == NULL);
                    CHECK(get_seconds(0) == before[i & 1] + ((i & 1) == player ? 13 : 0) + ((i & 1) ? 3 : 0));
                }
                restore_card();
                memcpy(tracker, old_tracker, sizeof(tracker));
            }
        }
    }
}

static void test_months (void) {
    now_s = NOW;
    memset(played, 0, sizeof(played));
    memset(tracker, 0, sizeof(tracker));
    reset = RESET_WARM;
    turn_on_menu();
    CHECK(players_add("Alice", "Tom") && player_choose(&menu, 0) == NULL);
    for (int with_file = 0; with_file < 2; with_file++) {
        snprintf(situation, sizeof(situation), "months, %s", with_file ? "another session" : "the first file");
        play(0, 0, 100);
        start_menu();
        play(0, 1, 30);
        start_menu();
        play(0, 0, 200);        // The flashcart still has this one
        remember_card();
        for (int polls = 0; polls < 12; polls++) {
            change_while_writing(polls, CUT, -1, false);
            for (int fault = 0; fault < FAULTS; fault++) {
                for (int step = 0; change_while_writing(polls, fault, step, false); step++) {}
            }
        }
        for (int fault = 0; fault < FAULTS; fault++) {
            for (int step = 0; change_while_writing(6, fault, step, true); step++) {}
        }
        turn_on();
        start_menu();
        check_months();
        CHECK(player_choose(&menu, 0) == NULL);
    }

    // The list of players was lost while the second one played. The first one doesn't get the time.
    snprintf(situation, sizeof(situation), "months, no list");
    CHECK(player_choose(&menu, 1) == NULL);
    play(1, 1, 40);
    break_list("sd:/menu/players/list of players.ini");
    start_menu();
    CHECK(players_current() == 0);
    poll(100);
    check_months();

    // An older menu started a game of the first player. The new one counts it, whoever was last.
    snprintf(situation, sizeof(situation), "months, an older menu");
    CHECK(player_choose(&menu, 0) == NULL && players_select(1));
    play(0, 0, 15);
    start_menu();
    CHECK(players_current() == 1 && !menu.after_game);
    play(1, 0, 25);
    start_menu();
    check_months();
}

/** A save for another player, with each step failing. It is there completely or not at all, and never over another one. */
static void test_save_copy (size_t size, bool over_unused) {
    turn_on();
    start_menu();
    path_t *game = path_create(OTHER_GAME);
    path_t *from = save_path_create(game, "sav", true, "");
    path_t *to = save_path_create(game, "sav", true, players_get(1)->folder);
    char *text = malloc(size + 1);
    for (size_t i = 0; i < size; i++) {
        text[i] = 'a' + (i * 7 + i / 512) % 26;
    }
    text[size] = '\0';
    put_file(path_get(from), text);
    snapshot_t *before = take_snapshot();
    char *unused = calloc(1, size + 1);
    memset(unused, 0xFF, size);
    if (over_unused) {
        put_file(path_get(to), unused);
    }
    remember_card();
    for (int fault = 0; fault < FAULTS; fault++) {
        for (int step = 0;; step += size > 4096 ? 5 : 1) {
            snprintf(situation, sizeof(situation), "copy of a save%s, size %zu, fault %d, step %d", over_unused ? " over an unused one" : "", size, fault, step);
            turn_on();
            set_fault(fault, step);
            save_copy_err_t err = save_path_create_folder(to, game) ? save_copy(path_get(from), path_get(to)) : SAVE_COPY_ERR_WRITE;
            bool happened = !power || (fault == FAILED_READ ? reads : writes) > step;
            faults_tried++;
            CHECK(happened || err == SAVE_COPY_OK);
            turn_on();
            check_files(before, "Other game.sav");
            // As the next start of the game looks at it
            bool there = safe_file_check(path_get(to), NULL, NULL) == FILE_FOUND;
            CHECK(there || err != SAVE_COPY_OK);
            if (there && save_copy_is_unused(path_get(to))) {
                CHECK(over_unused && err != SAVE_COPY_OK);
            } else if (there) {
                CHECK(save_copy(path_get(from), path_get(to)) == SAVE_COPY_ERR_EXISTS);
                uint8_t *copy = read_file(path_get(to), size);
                CHECK(copy && memcmp(copy, text, size) == 0);
                free(copy);
            }
            check_files(before, "Other game.sav");
            restore_card();
            if (!happened) {
                break;
            }
        }
    }
    turn_on();
    snprintf(situation, sizeof(situation), "copy of an empty save");
    if (over_unused) {
        // Nearly unused, or only zeros: a game wrote that.
        for (int i = 0; i < 3; i++) {
            memset(unused, i == 2 ? 0x01 : 0xFF, size);
            unused[i == 0 ? 0 : size - 1] = 'x';
            put_file(path_get(to), unused);
            CHECK(save_copy(path_get(from), path_get(to)) == SAVE_COPY_ERR_EXISTS);
        }
        CHECK(f_unlink(fat_path(path_get(to))) == FR_OK);
        FILE *f = fopen(path_get(to), "wb");
        for (size_t i = 0; i < size; i++) {
            fputc(0, f);
        }
        CHECK(fclose(f) == 0 && save_copy(path_get(from), path_get(to)) == SAVE_COPY_ERR_EXISTS);
        CHECK(f_unlink(fat_path(path_get(to))) == FR_OK);
    }
    memset(text, 0xFF, size);
    put_file(path_get(from), text);
    CHECK(save_copy(path_get(from), path_get(to)) == SAVE_COPY_ERR_EMPTY && file_is_missing(path_get(to)));
    CHECK(f_unlink(fat_path(path_get(from))) == FR_OK);
    CHECK(save_copy(path_get(from), path_get(to)) == SAVE_COPY_ERR_READ && file_is_missing(path_get(to)));
    CHECK(!save_copy_is_there(path_get(from)));
    remember_card();
    free(before);
    free(unused);
    free(text);
    path_free(from);
    path_free(to);
    path_free(game);
}

static void prepare (BYTE format, int cluster) {
    static uint8_t work[64 * 1024];
    MKFS_PARM options = { .fmt = format | FM_SFD, .au_size = cluster, .n_fat = 2 };
    memset(card, 0, (size_t)card_sectors * SECTOR);
    remember_card();
    CHECK(f_mount(&fs, "", 0) == FR_OK);
    CHECK(f_mkfs("", &options, work, sizeof(work)) == FR_OK);
    turn_on();
    put_file(GAME, "game");
    put_file(OTHER_GAME, "other game");
}

int main (void) {
    test_names();
    static const struct { BYTE format; int sectors, cluster; } cards[] = {
        { FM_FAT32, 72000, 512 }, { FM_FAT, 12000, 4096 }, { FM_EXFAT, 12000, 4096 }, { FM_EXFAT, 12000, 512 },
    };
    for (size_t i = 0; i < sizeof(cards) / sizeof(cards[0]); i++) {
        if (getenv("CARD") && atoi(getenv("CARD")) != (int)i) continue;
        card_sectors = cards[i].sectors;
        prepare(cards[i].format, cards[i].cluster);

        // One player: no list, no folder, and nobody is asked.
        start_menu();
        give_files(0, "first");
        start_menu();
        CHECK(players_get_state() == PLAYERS_OK && !player_start_needs_question(&menu) && !players_shown_name());
        CHECK(file_is_missing("sd:/menu/players/list of players.ini") && file_is_missing("sd:/menu/players"));
        CHECK(strcmp(history_folder, "sd:/menu/save_history") == 0 && strcmp(pak_folder, "sd:/menu/virtual_paks") == 0);
        remember_card();

        try_everything("first new player", add_and_name, "/Zoe - player ");
        CHECK(players_rename(1, "Alice") && strcmp(players_get(0)->name, "Tom") == 0);
        give_files(1, "second");
        try_everything("another new player", add, "/Zoe - player ");
        CHECK(players_rename(2, "Tom"));
        give_files(2, "third");
        CHECK(players_add("Tom", NULL) && strcmp(players_get(2)->folder, players_get(3)->folder) != 0);
        remember_card();
        test_failing_start();
        CHECK(player_choose(&menu, 2) == NULL);
        remember_card();
        test_failing_start();
        try_everything("choose the second", choose_next, NULL);
        try_everything("choose the first", choose_first, NULL);
        try_everything("rename", rename_one, NULL);
        try_everything("color", recolor, NULL);
        try_everything("no question", stop_asking, NULL);
        CHECK(players_set_asks(true) && !players_remove(0) && !players_remove(players_current()));
        gone = *players_get(1);
        try_everything("remove", remove_one, NULL);
        player_t found[8];
        CHECK(players_find_removed(found, 8) >= 1);
        try_everything("bring back", bring_back, NULL);
        // It has the name from when it was made, and the same files.
        CHECK(!players_bring_back(&gone) && strcmp(players_get(3)->folder, gone.folder) == 0);

        prepare(cards[i].format, cards[i].cluster);
        start_menu();
        give_files(0, "first");
        CHECK(players_add("Alice", "Tom"));
        give_files(1, "second");
        CHECK(players_add("Tom", NULL));
        give_files(2, "third");
        test_damaged_list();
        test_unused_save();
    test_time();
        test_save_copy(512, false);
        test_save_copy(32 * 1024, false);
        test_save_copy(512, true);
        test_save_copy(32 * 1024, true);

        prepare(cards[i].format, cards[i].cluster);
        test_months();

        prepare(cards[i].format, cards[i].cluster);
        test_same_name();

        prepare(cards[i].format, cards[i].cluster);
        test_time_after_errors();
    }
    printf("%d damaged folders\n", damaged_folders);
    printf("%d faults\n", faults_tried);
    return 0;
}
