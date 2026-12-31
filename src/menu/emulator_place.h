/**
 * @file emulator_place.h
 * @brief The file in which an emulator keeps the player's place in a game
 * @ingroup menu
 *
 * The menu makes it and tells the emulator which sectors of the card it has. The emulator writes them itself while the game runs, so the
 * console can be switched off right after. docs/development/place-file.md has the format.
 */

#ifndef EMULATOR_PLACE_H__
#define EMULATOR_PLACE_H__

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

typedef struct {
    bool found;
    time_t when;            /**< 0 if the clock wasn't set */
} emulator_place_t;

/**
 * @brief Look for the place of the current player.
 *
 * @param id Of the game, see emulated_game_t.
 */
emulator_place_t emulator_place_find (const char *id);

/**
 * @brief Give the emulator its file, which is made if there is none. Call it after the game was loaded into cartridge memory.
 *
 * @param goes_on The emulator goes to the place at once.
 * @return false if there is no file. The emulator then keeps a place only until the console is off.
 */
bool emulator_place_stage (const char *id, bool goes_on, time_t now);

/** @brief Nothing from the game before may be left for an emulator that would take it. */
void emulator_place_clear (void);

#endif // EMULATOR_PLACE_H__
