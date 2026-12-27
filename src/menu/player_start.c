/**
 * @file player_start.c
 * @brief Changing who plays, and who it is when the menu starts
 * @ingroup menu
 */

#include <libdragon.h>

#include "cart_load.h"
#include "flashcart/flashcart.h"
#include "player_start.h"
#include "players.h"
#include "save_history.h"
#include "views/views.h"
#include "virtual_pak.h"

#define PATH_LENGTH         (128)
#define HISTORY_FILE        "history.ini"
#define PLAYTIME_FILE       "playtime.ini"
#define PLAYTIME_WAITING_FILE "playtime_waiting.txt"
#define SAVE_HISTORY_FOLDER "save_history"
#define VIRTUAL_PAK_FOLDER  "virtual_paks"

static bool chosen = false;

static void set_chosen (void) {
    chosen = true;
    playtime_note_unknown_game();       // All lists were looked at
}

/** Count a game of the current player that is still in the flashcart. */
static void count_last_game (menu_t *menu) {
    path_t *last_game = menu->bookkeeping.history_items[0].primary_path;
    menu->after_game = playtime_finalize_active(&menu->playtime, path_has_value(last_game) ? path_get(last_game) : NULL,
        menu->current_time, &menu->after_game_seconds);
}

/** The flashcart needs a save file before the game starts, also for a game that never saves. */
static void remove_unused_save (menu_t *menu) {
    bookkeeping_item_t *last = &menu->bookkeeping.history_items[0];
    if (last->bookkeeping_type == BOOKKEEPING_TYPE_EMULATED && path_has_value(last->primary_path)) {
        cart_load_remove_unused_emulator_save(menu, last->primary_path);
    }
}

static void open_playtime (menu_t *menu, int player) {
    char path[PATH_LENGTH];
    players_get_path_of(player, PLAYTIME_FILE, path, sizeof(path));
    playtime_set_player(players_get(player)->folder);
    // Without a path it is empty, and nothing is written.
    playtime_init(players_get_state() != PLAYERS_UNREADABLE ? path : NULL);
    playtime_load(&menu->playtime);
}

/** Load what belongs to the current player, and count a game of theirs that is still in the flashcart. */
static void open_files (menu_t *menu) {
    char path[PATH_LENGTH];
    players_get_path(SAVE_HISTORY_FOLDER, path, sizeof(path));
    save_history_use_folder(path);
    players_get_path(VIRTUAL_PAK_FOLDER, path, sizeof(path));
    virtual_pak_use_folder(path);

    // Without a path they are empty, and nothing is written.
    bool known = players_get_state() != PLAYERS_UNREADABLE;
    players_get_path(HISTORY_FILE, path, sizeof(path));
    bookkeeping_init(known ? path : NULL);
    bookkeeping_load(&menu->bookkeeping);
    menu->bookkeeping.favorite_changes++;
    menu->load.load_history_id = -1;
    menu->load.load_favorite_id = -1;

    players_get_path_of(0, PLAYTIME_WAITING_FILE, path, sizeof(path));
    playtime_waiting_init(known ? path : NULL);
    open_playtime(menu, players_current());
    menu->after_game = false;
    menu->after_game_seconds = 0;
    if (known) {
        count_last_game(menu);
        remove_unused_save(menu);
    }
}

/** An older menu counts for the first player, whoever played last. The next game would take the place of that time. */
static void count_game_of_others (menu_t *menu) {
    if (players_get_state() != PLAYERS_OK || players_count() < 2 || menu->playtime.dirty || !playtime_has_uncounted_game()) {
        return;
    }
    bool counted = false;
    bool after_game = menu->after_game;
    for (int player = 0; player < players_count() && !counted; player++) {
        if (player != players_current()) {
            uint32_t seconds;
            open_playtime(menu, player);
            playtime_finalize_active(&menu->playtime, NULL, menu->current_time, &seconds);
            counted = !playtime_has_uncounted_game() && !menu->playtime.dirty;
        }
    }
    open_playtime(menu, players_current());
    if (!counted) {
        // Maybe the list can be read now.
        count_last_game(menu);
    }
    // If it was counted for somebody else, the last game of the current player is an older one.
    menu->after_game = after_game && !counted;
}

/** The next game takes the place of the last one in the flashcart, so try again if the start could not count that. */
static void count_again (menu_t *menu) {
    if (players_get_state() == PLAYERS_UNREADABLE) {
        return;
    }
    if (playtime_is_unreadable()) {
        bool after_game = menu->after_game;
        playtime_load(&menu->playtime);
        count_last_game(menu);
        menu->after_game = after_game;
    }
    playtime_save_if_dirty(&menu->playtime);
    count_game_of_others(menu);
}

void player_start_init (menu_t *menu) {
    chosen = false;
    players_init(menu->storage_prefix);
    if (players_get_state() == PLAYERS_OK) {
        players_create_folder(players_current());
    }
    open_files(menu);
    count_game_of_others(menu);
}

bool player_start_needs_question (menu_t *menu) {
    if (chosen || players_get_state() == PLAYERS_UNREADABLE) {
        return false;
    }
    if (players_get_state() == PLAYERS_OK) {
        bool warm = sys_reset_type() == RESET_WARM;
        // Without a game before it, the reset may have come before the answer.
        bool same = players_count() < 2 || (warm && (menu->after_game || !players_asks()));
        if (same) {
            count_again(menu);
        }
        if (same || (!players_asks() && player_choose(menu, 0) == NULL)) {
            set_chosen();
        }
    }
    return !chosen;
}

bool player_is_chosen (void) {
    return chosen;
}

const char *player_choose (menu_t *menu, int player) {
    count_again(menu);
    if (player == players_current() && players_is_settled()) {
        set_chosen();
        return NULL;
    }
    if (players_get_state() == PLAYERS_UNREADABLE) {
        return player_get_problem();
    }
    if (flashcart_save_is_open()) {
        // The flashcart still writes to the save of the last player.
        return "The player can't be changed now.\n\nTurn the N64 off and on again.";
    }
    if (!bookkeeping_flush(&menu->bookkeeping) || (menu->playtime.dirty && !playtime_is_unreadable())
        || !players_create_folder(player) || !players_select(player)) {
        return "The player can't be changed now.\n\nThe SD card may be full or write-protected.";
    }
    open_files(menu);
    count_game_of_others(menu);
    menu->after_game = false;
    menu->after_game_seconds = 0;
    view_load_rom_forget(menu);
    menu->browser.reload = true;    // It knows when each game was played
    set_chosen();
    return NULL;
}

const char *player_get_problem (void) {
    if (players_get_state() == PLAYERS_UNREADABLE) {
        return "The list of players can't be read, so the menu doesn't know whose saves to use.\n\n"
            "Games can't be started now. Turn the N64 off and on to try again. If it stays like this, check the SD card on a computer.";
    }
    if (!players_is_settled()) {
        return "The menu can't save who plays, so the next saves could go to somebody else.\n\nThe SD card may be full or write-protected.";
    }
    return NULL;
}
