#include <setjmp.h>
#include <stdarg.h>
#include <unistd.h>

#include "flashcart/flashcart.h"
#include "host.h"
#include "libdragon.h"
#include "menu/playtime.h"
#include "utils/file_printf.h"

static uint32_t session;    // seconds of the game that just ended
static uint32_t tracker[4]; // active, ROM hash, seconds; indexed by setting id

static bool counts = true;  // Or the flashcart can't measure the time

flashcart_err_t flashcart_get_setting_u32 (uint32_t id, uint32_t *value) {
    if (!counts) {
        return FLASHCART_ERR_INT;
    }
    *value = tracker[id];
    return FLASHCART_OK;
}

flashcart_err_t flashcart_set_setting_u32 (uint32_t id, uint32_t value) {
    if (!counts) {
        return FLASHCART_ERR_INT;
    }
    tracker[id] = value;
    return FLASHCART_OK;
}

bool rom_info_get_stable_id_for_path (const char *path, char *out, size_t out_len) {
    const char *name = strrchr(path, '/') + 1;
    snprintf(out, out_len, "%s%s", name[0] == ' ' ? "" : "ID-", name);     // The code of some homebrew is only spaces
    return true;
}

bool rom_info_get_stable_id_for_path_cached (const char *path, char *out, size_t out_len) {
    return false;
}

static const char OLD_FILE[] =
    "[stats]\ncount=3\n"
    "0_path=sd:/a.z64\n0_game_id=ID-a.z64\n0_total=100\n0_last_session=60\n0_last_played=1700000000\n"
    "0_active_start=0\n0_active=0\n0_play_count=2\n0_recent_count=1\n0_recent_0_duration=60\n0_recent_0_ended_at=1700000000\n"
    "1_path=\n1_total=5\n"
    "2_path=sd:/b=c.z64\n2_game_id=ID-b\n2_total=7\n2_recent_count=99\n9999999_path=sd:/x\n-1_path=sd:/x\n2_recent_7_duration=1\n";

static uint64_t ticks_us = 1;
static uint32_t tick;                // Time that passes each time someone looks at the clock
uint64_t get_ticks_us (void) { return ticks_us += tick; }
static bool music_is_low;
bool sound_music_needs_time (void) { return music_is_low; }

static reset_type_t reset_type = RESET_COLD;
reset_type_t sys_reset_type (void) { return reset_type; }


/** As the SC64 counts, in a game and in the menu. */
static void time_passes (uint32_t seconds) {
    if (tracker[1]) {
        tracker[3] += seconds;
    }
}

/** The SD card is full until it has room again. */
static void set_card_full (bool full) {
    delete_fails = full;
    if (full) {
        fill_card("playtime.ini");
    } else {
        remove("playtime.ini.tmp");
    }
}

/** The menu starts after a game, and later the next game starts. */
static void test_unreadable_list (void) {
    playtime_db_t db = {0};
    write_file("playtime.ini", OLD_FILE);
    playtime_load(&db);
    playtime_start_session(&db, "sd:/a.z64", 1700000100);
    char *list = read_file("playtime.ini");
    time_passes(50);

    // The menu starts and can't read the list. Its own time doesn't count, and neither does a game started now.
    break_file("playtime.ini");
    playtime_load(&db);
    CHECK(playtime_finalize_active(&db, NULL, 1700000200, &session));
    time_passes(1000);
    playtime_start_session(&db, "sd:/b=c.z64", 1700000300);
    time_passes(2000);
    CHECK(file_is_broken("playtime.ini"));

    // The next start can read it.
    remove("playtime.ini");
    write_file("playtime.ini", list);
    playtime_load(&db);
    playtime_finalize_active(&db, NULL, 1700000400, &session);
    CHECK(db.entries[0].total_seconds == 150 && db.entries[1].total_seconds == 7);
    time_passes(1000);
    CHECK(tracker[1] == 0 && tracker[3] == 50);
    playtime_load(&db);
    CHECK(!playtime_finalize_active(&db, NULL, 1700000500, &session) && db.entries[0].total_seconds == 150);
    CHECK(tracker[2] == 0 && tracker[3] == 0);
    free(list);
    playtime_free(&db);
}

/** The whole test writes with src/utils/file_printf.c, as the menu does. */
int __wrap_fprintf (FILE *f, const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    int length = file_vprintf(f, format, arguments);
    va_end(arguments);
    return length;
}

static bool no_memory;              // for a line that is longer than the buffer in file_printf.c
void *__real_malloc (size_t size);
void *__wrap_malloc (size_t size) { return no_memory && size > 256 ? NULL : __real_malloc(size); }

/** A line in the middle of the list can't be written. The old list stays, and later the new one is saved. */
static void test_no_memory (void) {
    playtime_db_t db = {0};
    char path[400] = "sd:/";
    memset(path + 4, 'x', 300);
    write_file("playtime.ini", OLD_FILE);
    playtime_load(&db);
    playtime_start_session(&db, path, 1700000100);
    playtime_start_session(&db, "sd:/last.z64", 1700000200);
    CHECK(playtime_save(&db));
    char *before = read_file("playtime.ini");
    CHECK(strstr(before, path) && strstr(before, "last.z64") > strstr(before, path));

    playtime_get(&db, "sd:/a.z64")->total_seconds = 12345;
    no_memory = true;
    CHECK(!playtime_save(&db) && db.dirty);
    CHECK(file_is("playtime.ini", before) && !read_file("playtime.ini.tmp"));
    no_memory = false;
    CHECK(playtime_save(&db) && !db.dirty);
    char *after = read_file("playtime.ini");
    CHECK(strstr(after, "0_total=12345\n") && strstr(after, path));
    free(before);
    free(after);
    remove("playtime.ini");
    playtime_free(&db);
    memset(tracker, 0, sizeof(tracker));
}

/** Saves fail while the card is full. The time of a game that ended is added once, when it has room. */
static void test_full_card (void) {
    playtime_db_t db = {0};
    write_file("playtime.ini", OLD_FILE);
    playtime_load(&db);
    playtime_start_session(&db, "sd:/a.z64", 1700000100);
    time_passes(50);

    // A single failure is not worth a message.
    playtime_load(&db);
    fill_card("playtime.ini");
    playtime_finalize_active(&db, NULL, 1700000200, &session);
    CHECK(session == 50 && !playtime_take_problem());
    playtime_load(&db);
    CHECK(db.entries[0].total_seconds == 150);
    playtime_finalize_active(&db, NULL, 1700000300, &session);
    CHECK(session == 0 && db.entries[0].total_seconds == 150);

    playtime_start_session(&db, "sd:/a.z64", 1700000400);
    time_passes(5);
    set_card_full(true);
    for (int i = 0; i < 3; i++) {
        playtime_load(&db);
        playtime_finalize_active(&db, NULL, 1700000500, &session);
        CHECK(playtime_take_problem() && !playtime_take_problem());
        // Another game doesn't take the place of the time that is not saved.
        playtime_start_session(&db, "sd:/b=c.z64", 1700000600);
        time_passes(20);
        CHECK(tracker[1] == 0 && tracker[3] == 5);
    }
    set_card_full(false);
    playtime_load(&db);
    playtime_finalize_active(&db, NULL, 1700000700, &session);
    playtime_load(&db);
    CHECK(db.entries[0].total_seconds == 155 && db.entries[1].total_seconds == 7);

    // The card has room again before the next game starts.
    playtime_start_session(&db, "sd:/a.z64", 1700000800);
    time_passes(5);
    set_card_full(true);
    playtime_load(&db);
    playtime_finalize_active(&db, NULL, 1700000900, &session);
    set_card_full(false);
    playtime_start_session(&db, "sd:/b=c.z64", 1700001000);
    time_passes(20);
    playtime_load(&db);
    playtime_finalize_active(&db, NULL, 1700001100, &session);
    CHECK(db.entries[0].total_seconds == 160 && db.entries[1].total_seconds == 27);
    playtime_free(&db);
}

/** Power is lost after the old file went and before the new one has its name. */
static void test_cut_save (void) {
    playtime_db_t db = {0};
    write_file("playtime.ini", OLD_FILE);
    playtime_load(&db);
    playtime_start_session(&db, "sd:/a.z64", 1700000100);
    time_passes(50);
    playtime_load(&db);
    power_cut_before_rename = true;
    playtime_finalize_active(&db, NULL, 1700000200, &session);
    power_cut_before_rename = false;
    CHECK(access("playtime.ini", F_OK) != 0);
    for (int i = 0; i < 2; i++) {
        playtime_load(&db);
        playtime_finalize_active(&db, NULL, 1700000300, &session);
        CHECK(db.entries[0].total_seconds == 150);
    }

    // A damaged line doesn't stand for a session.
    write_file("playtime.ini", "[stats]\ncount=1\ntracker=0000000a\n0_path=sd:/a.z64\n0_game_id=ID-a.z64\n0_total=100\n");
    tracker[1] = 0;
    tracker[2] = 10;
    tracker[3] = 0;
    playtime_load(&db);
    playtime_finalize_active(&db, NULL, 1700000350, &session);
    CHECK(tracker[2] == 10 && db.count == 1 && db.entries[0].total_seconds == 100);
    db.entries[0].total_seconds = 150;
    CHECK(playtime_save(&db));

    // The same game for the same time is a new session.
    playtime_start_session(&db, "sd:/a.z64", 1700000400);
    time_passes(50);
    playtime_load(&db);
    CHECK(playtime_finalize_active(&db, NULL, 1700000500, &session) && session == 50);
    CHECK(db.entries[0].total_seconds == 200);
    playtime_free(&db);
}

/** The save at the first start of a game fails, so the list doesn't have it after the game. */
static void test_first_session (void) {
    playtime_db_t db = {0};
    for (int in_history = 0; in_history < 2; in_history++) {
        memset(tracker, 0, sizeof(tracker));
        write_file("playtime.ini", OLD_FILE);
        playtime_load(&db);
        set_card_full(true);
        playtime_start_session(&db, "sd:/new.z64", 1700000100);
        set_card_full(false);
        time_passes(50);
        playtime_load(&db);
        CHECK(playtime_finalize_active(&db, in_history ? "sd:/new.z64" : "sd:/a.z64", 1700000200, &session));
        CHECK(db.count == (in_history ? 3 : 2) && session == (in_history ? 50 : 0));

        // Not in the history either: it is found when the game starts again.
        playtime_load(&db);
        playtime_finalize_active(&db, "sd:/a.z64", 1700000300, &session);
        playtime_start_session(&db, "sd:/new.z64", 1700000400);
        time_passes(7);
        playtime_load(&db);
        playtime_finalize_active(&db, NULL, 1700000500, &session);
        CHECK(db.count == 3 && db.entries[2].total_seconds == 57 && db.entries[2].play_count == 2);
        CHECK(db.entries[0].total_seconds == 100);
    }
    playtime_free(&db);
    remove("playtime.ini");
}

#define WAITING     "playtime_waiting.txt"

static void begin_waiting (playtime_db_t *db) {
    memset(tracker, 0, sizeof(tracker));
    remove(WAITING);
    write_file("playtime.ini", OLD_FILE);
    playtime_load(db);
}

/** The menu starts, after a game or not. */
static void menu_comes (playtime_db_t *db, time_t now) {
    playtime_load(db);
    playtime_finalize_active(db, NULL, now, &session);
    playtime_note_unknown_game();
}

static void play_unknown (playtime_db_t *db, const char *path, time_t now, uint32_t seconds) {
    set_card_full(true);
    fill_card("kim.ini");
    playtime_start_session(db, path, now);
    set_card_full(false);
    remove("kim.ini.tmp");
    time_passes(seconds);
    menu_comes(db, now + seconds);
}

/** Nothing could be saved when a game started. Its time waits while others are played. */
static void test_unknown_game (void) {
    playtime_db_t db = {0};
    begin_waiting(&db);
    for (int i = 0; i < 2; i++) {
        play_unknown(&db, "sd:/new.z64", 1700000100 + (i * 1000), 50);
        const char *problem = playtime_take_problem();
        CHECK(problem && strstr(problem, "which game it was") && !playtime_take_problem());

        // The next game takes its place in the flashcart.
        playtime_start_session(&db, "sd:/a.z64", 1700000300 + (i * 1000));
        time_passes(7);
        menu_comes(&db, 1700000400 + (i * 1000));
        CHECK(session == 7 && db.entries[0].total_seconds == 107u + (7 * i) && !playtime_take_problem());
    }
    playtime_start_session(&db, "sd:/new.z64", 1700005000);
    time_passes(5);
    menu_comes(&db, 1700006000);
    CHECK(session == 5 && db.count == 3 && db.entries[2].total_seconds == 105 && db.entries[2].play_count == 3);
    CHECK(db.entries[2].recent_sessions[0].duration_seconds == 5 && file_is(WAITING, "game seconds ended_at\n"));

    // The other file fails when the next game starts: the time stays in the flashcart, and that game isn't counted.
    play_unknown(&db, "sd:/other.z64", 1700007000, 30);
    break_file(WAITING);
    CHECK(!playtime_start_session(&db, "sd:/a.z64", 1700007200) && tracker[1] == 0 && tracker[3] == 30);
    remove(WAITING);
    CHECK(playtime_start_session(&db, "sd:/a.z64", 1700007200) && tracker[1] == 1 && tracker[3] == 0);
    char *text = read_file(WAITING);
    CHECK(text && strstr(text, " 30 1700007200\n"));
    free(text);
    playtime_free(&db);
}

/** The time finds its player, whoever plays in between. */
static void test_unknown_game_of_others (void) {
    playtime_db_t db = {0};
    begin_waiting(&db);
    playtime_set_player("Kim");
    playtime_init("kim.ini");
    playtime_load(&db);
    play_unknown(&db, "sd:/new.z64", 1700000000, 600);

    playtime_set_player("");
    playtime_init("playtime.ini");
    menu_comes(&db, 1700001000);
    playtime_start_session(&db, "sd:/new.z64", 1700002000);
    time_passes(3);
    menu_comes(&db, 1700003000);
    CHECK(session == 3 && db.entries[2].total_seconds == 3);

    playtime_set_player("Kim");
    playtime_init("kim.ini");
    menu_comes(&db, 1700004000);
    playtime_start_session(&db, "sd:/new.z64", 1700005000);
    time_passes(5);
    menu_comes(&db, 1700006000);
    CHECK(session == 5 && db.count == 1 && db.entries[0].total_seconds == 605);
    playtime_set_player("");
    playtime_init("playtime.ini");
    playtime_free(&db);
    remove("kim.ini");
}

static int saves_until_cut;
static jmp_buf cut;
static void cut_in_a_save (void) {
    if (saves_until_cut-- == 0) {
        longjmp(cut, 1);
    }
}

/** The list can't be read once, and power is lost after the time was saved as waiting. Then the list can be read again. */
static void test_unknown_game_is_known_again (void) {
    playtime_db_t db = {0};
    begin_waiting(&db);
    playtime_start_session(&db, "sd:/a.z64", 1700000000);
    time_passes(600);
    uint32_t hash = tracker[2];
    char *list = read_file("playtime.ini");
    remove("playtime.ini");
    menu_comes(&db, 1700001000);
    playtime_start_session(&db, "sd:/b=c.z64", 1700002000);
    tracker[1] = 0;
    tracker[2] = hash;
    tracker[3] = 600;
    remove("playtime.ini");
    write_file("playtime.ini", list);
    free(list);
    menu_comes(&db, 1700003000);
    CHECK(db.entries[0].total_seconds == 100 && tracker[3] == 0);
    playtime_start_session(&db, "sd:/a.z64", 1700004000);
    CHECK(db.entries[0].total_seconds == 700);
    playtime_free(&db);
}

/** Power is lost at any step of any save while waiting time is put away and taken back. */
static void test_unknown_game_cuts (void) {
    static playtime_db_t db;        // Survives longjmp
    static volatile int step;
    static volatile bool was_cut;
    int cuts = 0;
    for (step = 0;; step++) {
        begin_waiting(&db);
        play_unknown(&db, "sd:/new.z64", 1700000000, 50);
        playtime_take_problem();
        was_cut = false;
        saves_until_cut = step;
        rename_hook = cut_in_a_save;
        if (setjmp(cut) == 0) {
            playtime_start_session(&db, "sd:/a.z64", 1700001000);
            menu_comes(&db, 1700001000);
            playtime_start_session(&db, "sd:/new.z64", 1700002000);
        } else {
            was_cut = true;
            cuts++;
        }
        rename_hook = NULL;
        menu_comes(&db, 1700003000);
        playtime_start_session(&db, "sd:/a.z64", 1700004000);
        menu_comes(&db, 1700005000);
        playtime_start_session(&db, "sd:/new.z64", 1700006000);
        menu_comes(&db, 1700007000);
        playtime_entry_t *entry = playtime_get(&db, "sd:/new.z64");
        CHECK(entry && entry->total_seconds == 50 && playtime_get(&db, "sd:/a.z64")->total_seconds == 100);
        if (!was_cut) {
            break;
        }
    }
    CHECK(cuts >= 8);
    playtime_free(&db);
    remove(WAITING);
    remove("playtime.ini");
}

/** The player doesn't want to start a game that can't be saved. */
static void test_cancel (void) {
    playtime_db_t db = {0};
    memset(tracker, 0, sizeof(tracker));
    write_file("playtime.ini", OLD_FILE);
    playtime_load(&db);
    set_card_full(true);
    CHECK(playtime_start_session(&db, "sd:/a.z64", 1700000100) && db.dirty);
    playtime_cancel_session(&db, "sd:/a.z64");
    time_passes(50);
    CHECK(tracker[1] == 0 && tracker[3] == 0 && db.session_count == 0);
    CHECK(db.entries[0].play_count == 2 && !db.entries[0].active);
    set_card_full(false);
    playtime_save_if_dirty(&db);
    playtime_load(&db);
    CHECK(!playtime_finalize_active(&db, NULL, 1700000200, &session) && db.entries[0].total_seconds == 100);
    CHECK(db.entries[0].last_played == 1700000000);

    // A game that was never played is not in the list. Without a counter, nothing on the card may say that one runs.
    counts = false;
    playtime_start_session(&db, "sd:/new.z64", 1700000100);
    playtime_cancel_session(&db, "sd:/new.z64");
    playtime_start_session(&db, "sd:/a.z64", 1700000100);
    playtime_cancel_session(&db, "sd:/a.z64");
    playtime_load(&db);
    CHECK(!playtime_finalize_active(&db, NULL, 1700050000, &session) && db.count == 2 && db.entries[0].total_seconds == 100);
    counts = true;
    playtime_free(&db);
    remove("playtime.ini");
}

#define MONTHS      "playtime_months.txt"
#define DEC_31      1798675200      // 2026, midnight
#define HOUR        3600

static playtime_db_t months_db;

static time_t clock_now;
time_t time (time_t *now) { return now ? *now = clock_now : clock_now; }

static uint32_t waiting_sessions (void) {
    uint32_t waiting = 0;
    for (uint32_t i = 0; i < months_db.session_count; i++) {
        waiting += !months_db.sessions[i].is_counted;
    }
    return waiting;
}

/** The player looks at the menu for this many frames, after some seconds. */
static void menu_rests_for (int frames) {
    playtime_poll(&months_db, false);
    ticks_us += 4000000;
    while (frames-- > 0) {
        playtime_poll(&months_db, false);
    }
}

static void menu_rests (void) {
    menu_rests_for(20);
}

static void menu_starts_in_a_hurry (time_t now) {
    clock_now = now;
    playtime_load(&months_db);
    playtime_finalize_active(&months_db, NULL, now, &session);
}

/** The menu starts, and a game that ran is over. */
static void menu_starts (time_t now) {
    menu_starts_in_a_hurry(now);
    menu_rests();
}

static void play (const char *path, time_t start, uint32_t seconds) {
    playtime_start_session(&months_db, path, start);
    time_passes(seconds);
}

static void set_months_full (bool full) {
    delete_fails = full;
    if (full) {
        fill_card(MONTHS);
    } else {
        remove(MONTHS ".tmp");
    }
}

static bool months_are_quiet (const char *lines) {
    char *text = read_file(MONTHS);
    bool same = text && strcmp(strncmp(text, "counted=", 8) == 0 ? strchr(text, '\n') + 1 : text, lines) == 0;
    free(text);
    return same;
}

/** The lines after the first one. */
static bool months_are (const char *lines) {
    char *text = read_file(MONTHS);
    const char *found = text ? strchr(text, '\n') + 1 : "(missing)";
    bool same = strcmp(found, lines) == 0;
    if (!same) {
        fprintf(stderr, "Months: %s\n", found);
    }
    free(text);
    return same;
}

static void begin_months (void) {
    memset(tracker, 0, sizeof(tracker));
    remove(MONTHS);
    remove(MONTHS ".tmp");
    write_file("playtime.ini", "[stats]\ncount=0\n");
    menu_starts(DEC_31 - 1000);
}

static void test_months (void) {
    begin_months();
    CHECK(months_are(""));
    play("sd:/a.z64", DEC_31, HOUR);
    menu_starts(DEC_31 + HOUR);
    CHECK(months_are("2026-12 1 3600 ID-a.z64\n") && waiting_sessions() == 0);
    menu_starts(DEC_31 + HOUR);
    CHECK(months_are("2026-12 1 3600 ID-a.z64\n"));

    // From another folder, over the end of the year. The menu starts much later.
    play("sd:/moved/a.z64", DEC_31 + (23 * HOUR), 3 * HOUR);
    menu_starts(DEC_31 + (100 * HOUR));
    CHECK(months_are("2026-12 2 7200 ID-a.z64\n2027-01 0 7200 ID-a.z64\n"));

    // Another game, one that was only started, and one that ran for more than a month
    play("sd:/b.z64", DEC_31 + (101 * HOUR), 5);
    menu_starts(DEC_31 + (102 * HOUR));
    play("sd:/b.z64", DEC_31 + (103 * HOUR), 0);
    menu_starts(DEC_31 + (103 * HOUR));
    play("sd:/c.z64", DEC_31 + (24 * HOUR), 60 * 24 * HOUR);
    menu_starts(DEC_31 + (61 * 24 * HOUR));
    CHECK(months_are("2026-12 2 7200 ID-a.z64\n2027-01 0 7200 ID-a.z64\n2027-01 2 5 ID-b.z64\n"
        "2027-01 1 2678400 ID-c.z64\n2027-02 0 2419200 ID-c.z64\n2027-03 0 86400 ID-c.z64\n"));
}

static void test_months_clock (void) {
    begin_months();
    for (int i = 0; i < 2; i++) {
        play("sd:/  -00", DEC_31 - ((10 - i) * HOUR), 9);
        menu_starts(DEC_31 - ((9 - i) * HOUR));
    }
    CHECK(months_are("2026-12 2 18   -00\n"));

    begin_months();
    // No clock at all, one that went back during the game, and one that was set in between
    play("sd:/a.z64", 820454400, 100);
    menu_starts(820454500);
    play("sd:/a.z64", DEC_31, 100);
    menu_starts(820454500);
    play("sd:/a.z64", 820454400, 100);
    menu_starts(DEC_31);
    play("sd:/a.z64", DEC_31 + (900 * HOUR), 100);
    menu_starts(DEC_31);
    CHECK(months_are("") && waiting_sessions() == 0 && months_db.entries[0].total_seconds == 400);
    play("sd:/a.z64", DEC_31, 100);
    menu_starts(DEC_31 + 99);
    CHECK(months_are("2026-12 1 100 ID-a.z64\n"));
}

/** The clock goes on while the console is off. */
static void test_months_without_counter (void) {
    begin_months();
    counts = false;
    play("sd:/a.z64", DEC_31, 0);
    menu_starts(DEC_31 + (2 * HOUR));
    CHECK(months_are("2026-12 1 7200 ID-a.z64\n"));
    play("sd:/a.z64", DEC_31 + (3 * HOUR), 0);
    menu_starts(DEC_31 + (13 * HOUR));
    CHECK(months_are("2026-12 2 7200 ID-a.z64\n"));
    reset_type = RESET_WARM;
    play("sd:/a.z64", DEC_31 + (13 * HOUR), 0);
    menu_starts(DEC_31 + (18 * HOUR));
    CHECK(months_are("2026-12 3 25200 ID-a.z64\n"));
    reset_type = RESET_COLD;
    counts = true;
}

/** The first file starts with the sessions that are known. */
static void test_months_first (void) {
    static const char OLD[] = "[stats]\n0_path=sd:/a.z64\n0_game_id=ID-a.z64\n0_total=99999\n0_recent_count=5\n"
        "0_recent_0_duration=100\n0_recent_0_ended_at=1798675200\n0_recent_1_duration=50\n0_recent_1_ended_at=1798675000\n"
        "0_recent_2_duration=90000\n0_recent_2_ended_at=1796083200\n0_recent_3_duration=70\n0_recent_3_ended_at=820454500\n"
        "0_recent_4_duration=80\n0_recent_4_ended_at=1998675200\n"
        "1_path=sd:/b.z64\n1_game_id=ID-b.z64\n1_total=7\n";
    for (int i = 0; i < 2; i++) {
        begin_months();
        remove(MONTHS);
        write_file("playtime.ini", OLD);
        counts = i == 0;
        menu_starts(820454400);     // Not without a clock
        CHECK(!read_file(MONTHS));
        menu_starts(DEC_31);
        CHECK(months_are(i == 0 ? "2026-12 2 150 ID-a.z64\n2026-11 1 90000 ID-a.z64\n" : "2026-12 3 150 ID-a.z64\n"));
        char *first = read_file(MONTHS);
        menu_starts(DEC_31 + 10);
        CHECK(file_is(MONTHS, first));
        free(first);
    }
    counts = true;

    // The first file can't be written before another session is over.
    begin_months();
    write_file("playtime.ini", OLD);
    remove(MONTHS);
    set_months_full(true);
    menu_starts(DEC_31);
    play("sd:/a.z64", DEC_31 + 10, 1000);
    menu_starts(DEC_31 + 2000);
    CHECK(waiting_sessions() == 1);
    set_months_full(false);
    menu_starts(DEC_31 + 2000);
    CHECK(months_are("2026-12 3 1150 ID-a.z64\n2026-11 1 90000 ID-a.z64\n"));
}

static int cut_at, renames;
static jmp_buf power_off;

static void maybe_cut (void) {
    if (++renames == cut_at) {
        longjmp(power_off, 1);
    }
}

/** The power goes at every step of every save. Each session counts once. */
static void test_months_cuts (void) {
    rename_hook = maybe_cut;
    for (cut_at = 1; cut_at <= 12; cut_at++) {
        renames = -1000;
        begin_months();
        renames = 0;
        volatile int step = 0;
        if (setjmp(power_off) == 0) {
            play("sd:/a.z64", DEC_31, 100);
            step = 1;
            menu_starts(DEC_31 + 200);
            step = 2;
            play("sd:/b.z64", DEC_31 + 300, 30);
            step = 3;
            menu_starts(DEC_31 + 400);
            step = 4;
        }
        renames = -1000;
        // A game whose start wasn't saved doesn't run: the power is off.
        if (step == 0 || step == 2) {
            memset(tracker, 0, sizeof(tracker));
        }
        menu_starts(DEC_31 + 500);
        menu_starts(DEC_31 + 600);
        char *months = read_file(MONTHS);
        char *line = strstr(months, "ID-a");
        bool has_a = strstr(months, "2026-12 1 100 ID-a.z64\n"), has_b = strstr(months, "2026-12 1 30 ID-b.z64\n");
        CHECK(step == 0 || has_a);
        CHECK(!has_a || !strstr(line + 1, "ID-a"));
        CHECK(step < 3 || has_b);
        free(months);
    }
    CHECK(renames < 0);
    rename_hook = NULL;
}

/** What to do about a file that can't be read or written: keep the sessions and try again. */
static void test_months_failures (void) {
    begin_months();
    play("sd:/a.z64", DEC_31, 100);
    set_months_full(true);
    menu_starts(DEC_31 + 100);
    CHECK(waiting_sessions() == 1 && !playtime_take_problem() && months_are(""));
    menu_rests();
    CHECK(waiting_sessions() == 1);
    set_months_full(false);
    menu_rests();
    CHECK(waiting_sessions() == 0 && months_are("2026-12 1 100 ID-a.z64\n"));

    char *good = read_file(MONTHS);
    break_file(MONTHS);
    for (int i = 0; i < 70; i++) {
        play(i % 2 ? "sd:/a.z64" : "sd:/b.z64", DEC_31 + 1000 + (i * 100), 10);
        menu_starts(DEC_31 + 1050 + (i * 100));
    }
    CHECK(file_is_broken(MONTHS) && waiting_sessions() == 64);
    const char *problem = playtime_take_problem();
    CHECK(problem && strstr(problem, "each month") && !playtime_take_problem());
    remove(MONTHS);
    write_file(MONTHS, good);
    free(good);
    menu_starts(DEC_31 + 10000);
    CHECK(waiting_sessions() == 0 && months_are("2026-12 33 420 ID-a.z64\n2026-12 32 320 ID-b.z64\n"));
    menu_starts(DEC_31 + 10000);
    CHECK(months_are("2026-12 33 420 ID-a.z64\n2026-12 32 320 ID-b.z64\n"));

    // The counted ones are still in the list, but take no place from the next.
    play("sd:/c.z64", DEC_31 + 11000, 10);
    menu_starts(DEC_31 + 12000);
    menu_starts(DEC_31 + 13000);
    CHECK(months_are("2026-12 33 420 ID-a.z64\n2026-12 32 320 ID-b.z64\n2026-12 1 10 ID-c.z64\n"));
}

/** The start of a session could not be saved, or its game was not even known. The month still gets the time. */
static void test_months_without_start (void) {
    begin_months();
    play("sd:/a.z64", DEC_31, 100);
    menu_starts(DEC_31 + 200);
    set_card_full(true);
    play("sd:/a.z64", DEC_31 + 1000, 60);
    set_card_full(false);
    menu_starts(DEC_31 + 1060);
    CHECK(months_are("2026-12 2 160 ID-a.z64\n"));

    set_card_full(true);
    play("sd:/new.z64", DEC_31 + 2000, 30);
    set_card_full(false);
    menu_starts(DEC_31 + 2030);
    play("sd:/a.z64", DEC_31 + 3000, 1);
    menu_starts(DEC_31 + 3001);
    play("sd:/new.z64", DEC_31 + (24 * HOUR), 5);
    menu_starts(DEC_31 + (24 * HOUR) + 5);
    CHECK(months_are("2026-12 3 161 ID-a.z64\n2026-12 1 30 ID-new.z64\n2027-01 1 5 ID-new.z64\n"));
}

/** The file can't be read at one start. Its first line still has to name what playtime.ini lists after that. */
static void test_months_counted_before (void) {
    begin_months();
    play("sd:/a.z64", DEC_31, 100);
    menu_starts(DEC_31 + 200);
    char *good = read_file(MONTHS);
    break_file(MONTHS);
    menu_starts(DEC_31 + 300);
    play("sd:/b.z64", DEC_31 + 400, 30);
    remove(MONTHS);
    write_file(MONTHS, good);
    free(good);
    for (int i = 0; i < 6; i++) {
        menu_starts(DEC_31 + 500 + (i * 100));
        CHECK(months_are("2026-12 1 100 ID-a.z64\n2026-12 1 30 ID-b.z64\n"));
    }
}

/** Nothing is written before the first picture, or while the player does something. */
static void test_months_wait (void) {
    begin_months();
    play("sd:/a.z64", DEC_31, 100);
    menu_starts_in_a_hurry(DEC_31 + 200);
    CHECK(months_are(""));
    ticks_us += 5000000;            // The library, the look and the first folder are read
    for (int i = 0; i < 5; i++) {
        ticks_us += 900000;
        playtime_poll(&months_db, i > 0 && i < 4);
        CHECK(months_are(""));
    }
    ticks_us += 200000;
    for (int i = 0; i < 10; i++) {
        playtime_poll(&months_db, false);
    }
    CHECK(months_are("2026-12 1 100 ID-a.z64\n"));

    // They wait for the music, but not forever.
    begin_months();
    play("sd:/a.z64", DEC_31, 100);
    menu_starts_in_a_hurry(DEC_31 + 200);
    music_is_low = true;
    playtime_poll(&months_db, false);
    for (int i = 0; i < 9; i++) {
        ticks_us += 1000000;
        playtime_poll(&months_db, false);
        CHECK(months_are(""));
    }
    ticks_us += 1200000;
    for (int i = 0; i < 10; i++) {
        playtime_poll(&months_db, false);
    }
    music_is_low = false;
    CHECK(months_are("2026-12 1 100 ID-a.z64\n"));

    // Always a new game before the menu had a second of rest
    begin_months();
    for (int i = 0; i < 200; i++) {
        play("sd:/a.z64", DEC_31 + (i * 100), 10);
        menu_starts_in_a_hurry(DEC_31 + 50 + (i * 100));
        CHECK(waiting_sessions() <= 33);
    }
    menu_rests();
    CHECK(months_are("2026-12 200 2000 ID-a.z64\n"));
}

/** A large file takes many frames. A button makes it wait, and a game or a change of the list ends it. */
static void test_months_steps (void) {
    static char large[200000], expected[200100];
    int length = 0;
    for (int i = 0; i < 5000; i++) {
        length += sprintf(large + length, "2026-%02d 1 5 ID-%d\n", 1 + (i / 500), i);
    }
    strcpy(expected, large);
    strcat(expected, "2026-12 1 100 ID-a.z64\n");
    begin_months();
    write_file(MONTHS, large);
    play("sd:/a.z64", DEC_31, 100);
    menu_starts_in_a_hurry(DEC_31 + 200);
    tick = 100;
    int frames = 0;
    ticks_us += 5000000;
    playtime_poll(&months_db, false);
    ticks_us += 2000000;
    for (; waiting_sessions() > 0; frames++) {
        CHECK(frames < 1000 && !months_are_quiet(expected));
        playtime_poll(&months_db, frames == 50);
        if (frames == 50) {
            // Waits for a second, and doesn't begin again
            for (int i = 0; i < 100; i++) {
                playtime_poll(&months_db, false);
            }
            CHECK(waiting_sessions() == 1);
            ticks_us += 2000000;
        }
    }
    CHECK(frames > 150 && frames < 200 && months_are_quiet(expected));

    // A game starts in the middle, at every tenth frame.
    for (int at = 1; at < 200; at += 10) {
        tick = 0;
        begin_months();
        write_file(MONTHS, large);
        play("sd:/a.z64", DEC_31, 100);
        menu_starts_in_a_hurry(DEC_31 + 200);
        tick = 100;
        menu_rests_for(at);
        play("sd:/b.z64", DEC_31 + 300, 7);
        CHECK(access(MONTHS ".tmp", F_OK) != 0 || at > 160);
        tick = 0;
        menu_starts(DEC_31 + 400);
        menu_starts(DEC_31 + 500);
        char *text = read_file(MONTHS);
        CHECK(strstr(text, "2026-01 1 5 ID-0\n") && strstr(text, "2026-10 1 5 ID-4999\n2026-12 1 100 ID-a.z64\n2026-12 1 7 ID-b.z64\n"));
        free(text);
    }

    // Another list is loaded, or a game is removed from this one.
    for (int i = 0; i < 2; i++) {
        begin_months();
        write_file(MONTHS, large);
        play("sd:/a.z64", DEC_31, 100);
        menu_starts_in_a_hurry(DEC_31 + 200);
        tick = 100;
        menu_rests_for(30);
        if (i == 0) {
            playtime_load(&months_db);
        } else {
            playtime_remove(&months_db, &months_db.entries[0]);
            playtime_poll(&months_db, false);
            playtime_save_if_dirty(&months_db);
        }
        tick = 0;
        menu_rests();
        CHECK(months_are_quiet(expected));
    }
}

/** Many starts with power cuts and a card that fails now and then. No session is lost or counted twice. */
static void test_months_random (void) {
    static const char *const GAMES[] = { "a.z64", "b.z64", "c.z64", "d.z64" };
    rename_hook = maybe_cut;
    int wrong = 0;
    for (int seed = 0; seed < 40; seed++) {
        srand(seed);
        renames = cut_at = 0;
        begin_months();
        static uint32_t starts[4], seconds[4];
        static time_t now;
        static int step;
        memset(starts, 0, sizeof(starts));
        memset(seconds, 0, sizeof(seconds));
        now = DEC_31 - (40 * 24 * HOUR);
        for (step = 0; step < 120; step++) {
            now += 100 + (rand() % 50000);
            bool is_last = step == 119;
            char *list = read_file("playtime.ini"), *months = read_file(MONTHS);
            int trouble = is_last ? 0 : rand() % 8;
            bool is_list_broken = trouble == 1 && list, are_months_broken = trouble <= 2 && trouble > 0 && months;
            if (is_list_broken) {
                break_file("playtime.ini");
            }
            if (are_months_broken) {
                break_file(MONTHS);
            }
            bool is_full = trouble == 3 && months;      // Or the .tmp is the only copy, after a power cut
            if (is_full) {
                set_months_full(true);
            }
            renames = 0;
            cut_at = trouble == 4 ? 1 + (rand() % 6) : 0;
            if (setjmp(power_off) == 0) {
                menu_starts_in_a_hurry(now);
                tick = is_last ? 0 : rand() % 1500;
                is_last || rand() % 4 ? menu_rests_for(100) : menu_rests_for(rand() % 12);
            }
            cut_at = tick = 0;
            bool was_cut = trouble == 4 && renames > 0;
            if (is_full) {
                set_months_full(false);
            }
            if (is_list_broken) {
                remove("playtime.ini");
                write_file("playtime.ini", list);
            }
            if (are_months_broken) {
                remove(MONTHS);
                write_file(MONTHS, months);
            }
            free(list);
            free(months);
            if (is_list_broken || was_cut || is_last || rand() % 3 == 0) {
                continue;       // Off and on again
            }
            int game = rand() % 4;
            uint32_t length = rand() % 3 ? rand() % 9000 : 0;
            char path[32];
            snprintf(path, sizeof(path), "sd:/%s", GAMES[game]);
            now += 10;
            play(path, now, length);
            now += length;
            starts[game]++;
            seconds[game] += length;
        }
        // All months of a game together
        uint32_t file_starts[4] = { 0 }, file_seconds[4] = { 0 };
        char *text = read_file(MONTHS);
        for (char *line = strtok(text, "\n"); line; line = strtok(NULL, "\n")) {
            uint32_t line_starts, line_seconds;
            char game;
            if (sscanf(line, "%*s %u %u ID-%c", &line_starts, &line_seconds, &game) == 3) {
                file_starts[game - 'a'] += line_starts;
                file_seconds[game - 'a'] += line_seconds;
            }
        }
        free(text);
        for (int i = 0; i < 4; i++) {
            if (file_starts[i] != starts[i] || file_seconds[i] != seconds[i]) {
                fprintf(stderr, "seed %d, %s: %u starts and %u s, not %u and %u\n", seed, GAMES[i], file_starts[i], file_seconds[i], starts[i], seconds[i]);
                wrong++;
            }
        }
    }
    CHECK(wrong == 0);
    rename_hook = NULL;
}

/** Another list has its own file, next to it. */
static void test_months_other_list (void) {
    begin_months();
    play("sd:/a.z64", DEC_31, 100);
    menu_starts(DEC_31 + 100);
    char *first = read_file(MONTHS);

    CHECK(system("mkdir -p second.player") == 0);
    memset(tracker, 0, sizeof(tracker));
    playtime_init("second.player/playtime.ini");
    playtime_load(&months_db);
    CHECK(months_db.count == 0 && waiting_sessions() == 0);
    play("sd:/a.z64", DEC_31 + 200, 30);
    menu_starts(DEC_31 + 300);
    CHECK(file_is(MONTHS, first));
    char *second = read_file("second.player/" MONTHS);
    CHECK(second && strstr(second, "\n2026-12 1 30 ID-a.z64\n"));
    free(first);
    free(second);

    memset(tracker, 0, sizeof(tracker));
    playtime_init("playtime.ini");
    menu_starts(DEC_31 + 400);
    CHECK(months_are("2026-12 1 100 ID-a.z64\n") && months_db.entries[0].total_seconds == 100);
}

/** Changed on a PC, or damaged. What isn't understood stays. */
static void test_months_odd_file (void) {
    begin_months();
    char odd[3000] = "2026-12 x y ID-a.z64\r\n2026-12 1 5 ID-a.z64\r\n2026-12 1 5 ID-a.z64x\n\n2026-12\n";
    size_t length = strlen(odd);
    memset(odd + length, 'z', 2500);
    strcpy(odd + length + 2500, "\n2026-11 9 9 ID-a.z64");
    write_file(MONTHS, odd);
    play("sd:/a.z64", DEC_31, 100);
    menu_starts(DEC_31 + 100);
    char expected[3100] = "2026-12 x y ID-a.z64\r\n2026-12 2 105 ID-a.z64\n2026-12 1 5 ID-a.z64x\n\n2026-12\n";
    strcat(expected, odd + length);
    strcat(expected, "\n");
    CHECK(months_are(expected));
}

/** Save the files given on the command line once, to compare them. */
static int save_files (int count, char **paths) {
    for (int i = 0; i < count; i++) {
        playtime_db_t db = {0};
        playtime_init(paths[i]);
        playtime_load(&db);
        CHECK(playtime_save(&db));
        playtime_free(&db);
    }
    return 0;
}

int main (int argc, char **argv) {
    if (argc > 1) {
        return save_files(argc - 1, argv + 1);
    }
    setenv("TZ", "UTC", 1);
    playtime_db_t db = {0};
    playtime_init("playtime.ini");
    playtime_waiting_init("playtime_waiting.txt");
    test_months();
    test_months_clock();
    test_months_without_counter();
    test_months_first();
    test_months_cuts();
    test_months_failures();
    test_months_without_start();
    test_months_counted_before();
    test_months_wait();
    test_months_steps();
    test_months_random();
    test_months_other_list();
    test_months_odd_file();
    playtime_free(&months_db);
    memset(tracker, 0, sizeof(tracker));
    test_no_memory();
    test_unreadable_list();
    test_full_card();
    test_cut_save();
    test_first_session();
    test_unknown_game();
    test_unknown_game_of_others();
    test_unknown_game_is_known_again();
    test_unknown_game_cuts();
    test_cancel();

    // Files written by earlier versions still load. Entries without a path are dropped.
    write_file("playtime.ini", OLD_FILE);
    playtime_load(&db);
    CHECK(db.count == 2);
    CHECK(strcmp(db.entries[0].path, "sd:/a.z64") == 0 && db.entries[0].total_seconds == 100);
    CHECK(db.entries[0].play_count == 2 && db.entries[0].recent_sessions[0].duration_seconds == 60);
    CHECK(strcmp(db.entries[1].path, "sd:/b=c.z64") == 0 && db.entries[1].total_seconds == 7);
    CHECK(db.entries[1].recent_sessions_count == PLAYTIME_RECENT_SESSIONS_MAX);

    // Same text after a save and a load.
    CHECK(playtime_save(&db));
    char *first = read_file("playtime.ini");
    playtime_load(&db);
    CHECK(playtime_save(&db) && file_is("playtime.ini", first));

    // The card is full after a game: nothing is lost and the time is counted once it can be saved.
    playtime_start_session(&db, "sd:/a.z64", 1700000100);
    CHECK(tracker[1] == 1 && tracker[2] != 0);
    tracker[3] = 50;
    playtime_load(&db);
    set_card_full(true);
    playtime_finalize_active(&db, NULL, 1700000200, &session);
    CHECK(tracker[3] == 50);
    set_card_full(false);
    playtime_load(&db);
    CHECK(db.entries[0].total_seconds == 100);
    CHECK(!playtime_finalize_active(&db, NULL, 1700000200, &session));  // The game was before the start that could not save it
    CHECK(!playtime_finalize_active(&db, NULL, 1700000200, &session));
    CHECK(session == 0);
    playtime_load(&db);
    CHECK(tracker[1] == 0 && db.entries[0].total_seconds == 150);

    // A file that can't be read is not replaced with an empty list.
    break_file("playtime.ini");
    playtime_load(&db);
    CHECK(!playtime_save(&db) && file_is_broken("playtime.ini"));

    // The time of the last game waits until the list can be read.
    tracker[1] = 1;
    tracker[2] = 5;
    tracker[3] = 50;
    playtime_finalize_active(&db, NULL, 1700000300, &session);
    CHECK(tracker[1] == 0 && tracker[2] == 5 && tracker[3] == 50);
    tracker[2] = tracker[3] = 0;
    remove("playtime.ini");
    playtime_load(&db);
    CHECK(playtime_save(&db));

    // A full list doesn't write outside the array.
    char path[32];
    for (int i = 0; i < 5000; i++) {
        snprintf(path, sizeof(path), "sd:/%d.z64", i);
        if (db.count == 4094) {
            break;
        }
        db.dirty = false;
        playtime_init(NULL);
        playtime_start_session(&db, path, 1700000300);
    }
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof(path), "sd:/new%d.z64", i);
        playtime_start_session(&db, path, 1700000300);
    }
    CHECK(db.count == 4096);

    // Remove one in the middle and the last one.
    playtime_remove(&db, playtime_get(&db, "sd:/7.z64"));
    playtime_remove(&db, playtime_get(&db, "sd:/new1.z64"));
    CHECK(db.count == 4094 && db.dirty && !playtime_get(&db, "sd:/7.z64") && !playtime_get(&db, "sd:/new1.z64"));
    CHECK(playtime_get(&db, "sd:/8.z64") && playtime_get(&db, "sd:/6.z64") && playtime_get(&db, "sd:/new0.z64"));

    playtime_free(&db);
    free(first);
    return 0;
}
