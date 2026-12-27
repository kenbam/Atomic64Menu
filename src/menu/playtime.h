/**
 * @file playtime.h
 * @brief Playtime tracking
 * @ingroup menu
 */

#ifndef PLAYTIME_H__
#define PLAYTIME_H__

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "playtime_waiting.h"
#include "rom_info.h"

#define PLAYTIME_RECENT_SESSIONS_MAX 5

typedef struct {
    uint64_t duration_seconds;
    int64_t ended_at;
} playtime_session_t;

typedef struct {
    char *path;                 // set it with playtime_set_path
    uint32_t path_hash;
    char game_id[ROM_STABLE_ID_LENGTH];
    uint64_t total_seconds;
    uint64_t last_session_seconds;
    int64_t last_played;
    int64_t active_start;
    uint32_t play_count;
    bool active;
    playtime_session_t recent_sessions[PLAYTIME_RECENT_SESSIONS_MAX];
    uint32_t recent_sessions_count;
} playtime_entry_t;

/** A session on its way to the file with the months. See playtime_months.h. */
typedef struct {
    int64_t started_at;
    uint32_t seconds;
    bool is_open;               // Its time isn't known yet
    bool is_counted;            // The other file has it, but playtime.ini still lists it
    char *game;                 // The game id, or the path without one
} playtime_new_session_t;

typedef struct {
    playtime_entry_t *entries;
    uint32_t count;
    playtime_waiting_t added;   // Is counted here, but may still be in the file with the waiting sessions
    playtime_new_session_t *sessions;
    uint32_t session_count;
    bool dirty;
} playtime_db_t;

void playtime_init(char *path);
/** @brief Set the folder of the player, empty for the first one. The flashcart then knows whose game it counts. */
void playtime_set_player(const char *folder);
void playtime_load(playtime_db_t *db);

/** @brief Whether the firmware of the flashcart counts the time of a game, see docs/31_file_browser.md. */
bool playtime_is_counted_by_flashcart (void);
/** @brief Whether the flashcart still has the time of a game that is not counted in the loaded list. */
bool playtime_has_uncounted_game (void);
/** @brief Nobody's list has the game in the flashcart: tell the player. */
void playtime_note_unknown_game (void);
/** @brief Whether the file is there but could not be read. Nothing is saved then, or the file would be lost. */
bool playtime_is_unreadable (void);
bool playtime_save(playtime_db_t *db);
void playtime_save_if_dirty(playtime_db_t *db);

/** @brief Change the path of an entry. Returns false if there is not enough memory. */
bool playtime_set_path(playtime_entry_t *entry, const char *path);
/**
 * @brief Count the time of the game that ran before the menu. Returns true if there was one, and sets `seconds` to its time.
 * `last_game` is the newest game of the history, for a game whose first save failed. It may be NULL.
 */
bool playtime_finalize_active(playtime_db_t *db, const char *last_game, time_t now, uint32_t *seconds);

/**
 * @brief Save again a few seconds after a save failed, and count the new sessions for their month.
 * @param is_busy The player presses something or a game starts, so the months wait.
 */
void playtime_poll(playtime_db_t *db, bool is_busy);
/** @brief What the player has to know about time that isn't saved, or NULL. Each comes once. */
const char *playtime_take_problem(void);

/**
 * @brief Count from now on for this game.
 *
 * Returns false if it isn't counted, because the time of the last game can't be saved. If that is saved, but not the start of this game,
 * `db->dirty` stays true.
 */
bool playtime_start_session(playtime_db_t *db, const char *path, time_t now);
/** @brief The game was not started after all. */
void playtime_cancel_session(playtime_db_t *db, const char *path);
/** Set the time a game was played last, when the time itself is counted for something else such as its disk. */
void playtime_mark_played(playtime_db_t *db, const char *path, time_t now);
playtime_entry_t *playtime_get(playtime_db_t *db, const char *path);
playtime_entry_t *playtime_get_if_cached(playtime_db_t *db, const char *path);
/** @brief Forget a game. Pointers to other entries are no longer valid. */
void playtime_remove(playtime_db_t *db, playtime_entry_t *entry);
void playtime_free(playtime_db_t *db);

#endif /* PLAYTIME_H__ */
