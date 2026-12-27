/**
 * @file playtime_waiting.h
 * @brief The time of games that could not be saved when they were started, in one file for all players
 * @ingroup menu
 */

#ifndef PLAYTIME_WAITING_H__
#define PLAYTIME_WAITING_H__

#include <stdbool.h>
#include <stdint.h>

/** One session. All three fields together tell it apart. */
typedef struct {
    uint32_t rom_hash;          // As in the flashcart, so it also stands for the player. 0 for none
    uint32_t seconds;
    int64_t ended_at;
} playtime_waiting_t;

/** @param path NULL if nothing can be saved. */
void playtime_waiting_init (const char *path);

/** @brief Save a session. Returns false if that fails. */
bool playtime_waiting_add (uint32_t rom_hash, uint32_t seconds, int64_t ended_at);

/** @brief Look for a session of this game with this length. Returns false if the file can't be read. */
bool playtime_waiting_look_for (uint32_t rom_hash, uint32_t seconds, bool *found);

/** @brief Get any session of a game. Returns false if there is none, or if the file can't be read. */
bool playtime_waiting_find (uint32_t rom_hash, playtime_waiting_t *session);

/** @brief Returns true if the session is not in the file any more. */
bool playtime_waiting_remove (const playtime_waiting_t *session);

#endif
