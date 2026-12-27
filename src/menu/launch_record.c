/**
 * @file launch_record.c
 * @brief Writes down that a game starts
 * @ingroup menu
 */

#include <libdragon.h>

#include "flashcart/sector_cache.h"
#include "launch_record.h"
#include "sound.h"
#include "utils/hash.h"

#define TRY_FOR_US  (3000000)
#define PAUSE_US    (250000)

static uint32_t asked_for = 0;      // The game, until the card can be written again
static bool asked_about_last_game;  // Its time could not be saved, which another save doesn't show

/** What can't be read isn't written either, and the player was told so when the menu started. */
static bool save (menu_t *menu) {
    playtime_save_if_dirty(&menu->playtime);
    return bookkeeping_flush(&menu->bookkeeping) && (!menu->playtime.dirty || playtime_is_unreadable());
}

bool launch_record (menu_t *menu, path_t *game, path_t *other, bookkeeping_item_types_t type) {
    uint32_t id = (uint32_t)fnv1a64_str(path_get(game));
    bool was_asked = asked_for == id && (asked_about_last_game || !save(menu));
    asked_for = 0;
    bookkeeping_history_add(&menu->bookkeeping, game, other, type);
    bool started = false;
    uint64_t start = get_ticks_us();
    while (true) {
        started = started || playtime_start_session(&menu->playtime, path_get(game), menu->current_time);
        bool saved = save(menu);
        if ((started && saved) || was_asked) {
            return true;
        }
        if (sector_cache_card_is_dead() || get_ticks_us() - start > TRY_FOR_US) {
            break;
        }
        for (uint64_t paused = get_ticks_us(); get_ticks_us() - paused < PAUSE_US;) {
            sound_poll_if_low();
        }
    }
    if (started) {
        playtime_cancel_session(&menu->playtime, path_get(game));
    }
    asked_for = id;
    asked_about_last_game = !started;
    return false;
}
