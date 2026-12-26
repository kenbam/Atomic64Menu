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

/** As the SC64 counts, in a game and in the menu. */
static void time_passes (uint32_t seconds) {
    if (tracker[1]) {
        tracker[3] += seconds;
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
    CHECK(playtime_finalize_active(&db, 1700000200, &session));
    time_passes(1000);
    playtime_start_session(&db, "sd:/b=c.z64", 1700000300);
    time_passes(2000);
    CHECK(file_is_broken("playtime.ini"));

    // The next start can read it.
    remove("playtime.ini");
    write_file("playtime.ini", list);
    playtime_load(&db);
    playtime_finalize_active(&db, 1700000400, &session);
    CHECK(db.entries[0].total_seconds == 150 && db.entries[1].total_seconds == 7);
    CHECK(tracker[1] == 0 && tracker[2] == 0 && tracker[3] == 0);
    time_passes(1000);
    playtime_load(&db);
    CHECK(!playtime_finalize_active(&db, 1700000500, &session) && db.entries[0].total_seconds == 150);
    free(list);
    playtime_free(&db);
}

/** The save after a game fails, and a later one works. */
static void test_late_save (void) {
    playtime_db_t db = {0};
    write_file("playtime.ini", OLD_FILE);
    playtime_load(&db);
    playtime_start_session(&db, "sd:/a.z64", 1700000100);
    time_passes(50);
    playtime_load(&db);
    fill_card("playtime.ini");
    playtime_finalize_active(&db, 1700000200, &session);
    time_passes(1000);
    CHECK(tracker[3] == 50 && db.entries[0].total_seconds == 150);
    playtime_save_if_dirty(&db);
    CHECK(tracker[2] == 0 && tracker[3] == 0);
    playtime_load(&db);
    CHECK(!playtime_finalize_active(&db, 1700000300, &session) && db.entries[0].total_seconds == 150);

    // Or the next game starts first
    playtime_start_session(&db, "sd:/a.z64", 1700000400);
    time_passes(5);
    playtime_load(&db);
    fill_card("playtime.ini");
    playtime_finalize_active(&db, 1700000500, &session);
    playtime_start_session(&db, "sd:/b=c.z64", 1700000600);
    time_passes(20);
    playtime_load(&db);
    playtime_finalize_active(&db, 1700000700, &session);
    CHECK(db.entries[0].total_seconds == 155 && db.entries[1].total_seconds == 27);
    playtime_free(&db);
    remove("playtime.ini");
}

int main (void) {
    playtime_db_t db = {0};
    playtime_init("playtime.ini");
    test_unreadable_list();
    test_late_save();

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
    fill_card("playtime.ini");
    playtime_load(&db);
    playtime_finalize_active(&db, 1700000200, &session);
    CHECK(tracker[3] == 50);
    playtime_load(&db);
    CHECK(db.entries[0].total_seconds == 100);
    CHECK(!playtime_finalize_active(&db, 1700000200, &session));  // The game was before the start that could not save it
    CHECK(!playtime_finalize_active(&db, 1700000200, &session));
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
    playtime_finalize_active(&db, 1700000300, &session);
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

    playtime_free(&db);
    free(first);
    return 0;
}
