/**
 * @file suspend.h
 * @brief A panel over a running game, to leave it without the reset button
 *
 * Follows the save states for the SC64 by John Steinmeyer and contributors
 * (N64FlashcartMenu fork, AGPL-3.0). The code is new, see resident/stub.S for what it takes from there.
 * @ingroup suspend
 */

#ifndef SUSPEND_H__
#define SUSPEND_H__

#include <stdbool.h>
#include <stddef.h>

#include "boot/cic.h"
#include "resident/config.h"
#include "resident/state_format.h"

/**
 * @brief Check if the flashcart, the console and the game allow the panel.
 *
 * @param game_code The game code of the ROM.
 * @param rom_size Size of the ROM in bytes.
 * @return NULL if they do, or the reason why not, for the player.
 */
const char *suspend_get_obstacle(const char game_code[4], size_t rom_size);

/** @brief Check if a state fits behind a ROM of this size. The panel offers to suspend the game then. */
bool suspend_has_room(size_t rom_size);

/** @brief What the panel could not say, because the game showed no picture that it can draw on. */
typedef enum {
    SUSPEND_NO_FAILURE,
    SUSPEND_FAILED_SUSPENDING,      /**< The menu started, but there is no state */
    SUSPEND_FAILED_GAME_WENT_ON,    /**< The player went on playing, and may have saved since */
    SUSPEND_FAILED_GOING_ON,        /**< Going on from a state */
} suspend_failure_t;

/** @brief Whether the panel started the menu, and not the power switch. True only once. */
bool suspend_has_left_game(void);

/** @brief What went wrong since the last start of the menu. Tells it only once. */
suspend_failure_t suspend_get_failure(void);

/**
 * @brief Read the panel from the ROM of the menu. Call it before a game is loaded, which overwrites that.
 *
 * @return false if there is not enough memory.
 */
bool suspend_read_panel(void);

/**
 * @brief Copy the panel to the cartridge memory above the game. Call it after suspend_read_panel() and after the game was loaded.
 *
 * @param save_size 0 if the game has none.
 * @param has_place There is a place that a new one would replace. The panel says so.
 * @param origin Becomes part of a new place, see suspended_game_get_origin().
 */
void suspend_stage(size_t rom_size, size_t save_size, suspend_support_t support, bool has_place, const state_origin_t *origin);

/**
 * @brief The same for an emulator, which installs the panel itself when it starts. Call it for every emulator, so that no old mark stays.
 *
 * @param rom_size Up to the end of the emulated game.
 * @param enabled Only after suspend_read_panel().
 */
void suspend_stage_emulator(size_t rom_size, size_t save_size, bool enabled);

/**
 * @brief Make the game that is about to start watch for the buttons.
 *
 * Call it after suspend_stage(), and after the IPL3 was copied to DMEM. Overwrites memory from 0x80700000.
 *
 * @param cic_type The type of CIC of the game.
 * @param go_on Load the state that is in cartridge memory, some seconds after the start.
 * @return true if it will. The RDRAM must not be reset then.
 *         false if the game doesn't start with a known IPL3. Nothing is changed then.
 */
bool suspend_install(cic_type_t cic_type, bool go_on);

#endif // SUSPEND_H__
