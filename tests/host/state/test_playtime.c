#include <unistd.h>

#include "flashcart/flashcart.h"
#include "host.h"
#include "menu/playtime.h"

static uint32_t session;    // seconds of the game that just ended
static uint32_t tracker[4]; // active, ROM hash, seconds; indexed by setting id

flashcart_err_t flashcart_get_setting_u32 (uint32_t id, uint32_t *value) {
    *value = tracker[id];
    return FLASHCART_OK;
}

flashcart_err_t flashcart_set_setting_u32 (uint32_t id, uint32_t value) {
    tracker[id] = value;
    return FLASHCART_OK;
}

bool rom_info_get_stable_id_for_path (const char *path, char *out, size_t out_len) {
    snprintf(out, out_len, "ID-%s", strrchr(path, '/') + 1);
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

uint64_t get_ticks_us (void) { return 0; }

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
    CHECK(session == 50 && !playtime_take_failure());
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
        CHECK(playtime_take_failure() && !playtime_take_failure());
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
    playtime_db_t db = {0};
    playtime_init("playtime.ini");
    test_unreadable_list();
    test_full_card();
    test_cut_save();
    test_first_session();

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
