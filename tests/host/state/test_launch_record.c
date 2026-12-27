#include "flashcart/sector_cache.h"
#include "host.h"
#include "menu/launch_record.h"

static uint64_t now_us;
uint64_t get_ticks_us (void) { return now_us += 1000; }

static bool card_is_dead, list_is_unreadable;
static uint64_t card_works_at;      // Until then nothing is saved
static bool last_game_is_unsaved;   // Its time is still in the flashcart
static bool history_is_unsaved;
static bool list_waits_forever;     // The file for unknown games fails
static int added, started, cancelled;
static const char *game = "sd:/a.z64";

bool sector_cache_card_is_dead (void) { return card_is_dead; }
bool playtime_is_unreadable (void) { return list_is_unreadable; }
char *path_get (path_t *path) { return (char *)game; }

void bookkeeping_history_add (bookkeeping_t *books, path_t *game, path_t *other, bookkeeping_item_types_t type) {
    added++;
    history_is_unsaved = now_us < card_works_at;
}

bool bookkeeping_flush (bookkeeping_t *books) {
    history_is_unsaved = history_is_unsaved && now_us < card_works_at;
    return !history_is_unsaved;
}

void playtime_save_if_dirty (playtime_db_t *db) {
    if (db->dirty && now_us >= card_works_at && !list_is_unreadable) {
        db->dirty = last_game_is_unsaved = false;
    }
}

bool playtime_start_session (playtime_db_t *db, const char *path, time_t now) {
    db->dirty = true;
    playtime_save_if_dirty(db);
    if (last_game_is_unsaved || list_waits_forever) {
        return false;
    }
    started++;
    return true;
}

void playtime_cancel_session (playtime_db_t *db, const char *path) { cancelled++; }

static bool start (menu_t *menu, uint64_t works_after) {
    added = started = cancelled = 0;
    card_works_at = works_after == UINT64_MAX ? works_after : now_us + works_after;
    return launch_record(menu, NULL, NULL, BOOKKEEPING_TYPE_ROM);
}

int main (void) {
    static menu_t menu;
    uint64_t before = now_us;
    CHECK(start(&menu, 0) && added == 1 && started == 1 && now_us - before < 100000);

    // A short outage
    CHECK(start(&menu, 1500000) && started == 1 && !menu.playtime.dirty && !history_is_unsaved);
    last_game_is_unsaved = true;
    CHECK(start(&menu, 1500000) && started == 1 && !menu.playtime.dirty);

    // A long one: one question, and then the game starts without waiting again.
    CHECK(!start(&menu, UINT64_MAX) && started == 1 && cancelled == 1);
    before = now_us;
    CHECK(start(&menu, UINT64_MAX) && cancelled == 0 && now_us - before < 100000);
    // Another game asks again, and so does this one after the card worked in between.
    CHECK(!start(&menu, UINT64_MAX));
    game = "sd:/b.z64";
    CHECK(!start(&menu, UINT64_MAX));
    card_works_at = 0;
    menu.playtime.dirty = history_is_unsaved = false;
    CHECK(!start(&menu, UINT64_MAX));
    CHECK(start(&menu, 0));
    last_game_is_unsaved = true;
    CHECK(!start(&menu, UINT64_MAX) && started == 0 && cancelled == 0);
    CHECK(start(&menu, 0));

    // Only the time of the last game can't be saved. The player can still start the next one.
    list_waits_forever = true;
    CHECK(!start(&menu, 0));
    CHECK(start(&menu, 0) && started == 0);
    list_waits_forever = false;
    CHECK(start(&menu, 0) && started == 1);

    // A card that is gone doesn't come back.
    card_is_dead = true;
    before = now_us;
    CHECK(!start(&menu, UINT64_MAX) && now_us - before < 100000);
    card_is_dead = false;
    CHECK(start(&menu, 0));

    // A list that can't be read was told at the start of the menu.
    list_is_unreadable = true;
    CHECK(start(&menu, 0));
    return 0;
}
