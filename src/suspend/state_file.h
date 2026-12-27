/**
 * @file state_file.h
 * @brief Suspended games on the SD card
 * @ingroup suspend
 *
 * A game that is suspended only leaves its state in cartridge memory, see resident/state.c. The menu writes it to the SD
 * card after it started. To go on, the menu puts the file back there and checks all of it before the game starts.
 */

#ifndef SUSPEND_STATE_FILE_H__
#define SUSPEND_STATE_FILE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "resident/state_format.h"

typedef enum {
    STATE_FILE_OK,
    STATE_FILE_MISSING,
    STATE_FILE_ERR_DAMAGED,         /**< Something in it changed, or it is incomplete */
    STATE_FILE_ERR_OTHER_VERSION,   /**< Made by another version of the menu */
    STATE_FILE_ERR_OTHER_GAME,
    STATE_FILE_ERR_OTHER_FILE,      /**< The same game, but the contents of its ROM file are different */
    STATE_FILE_ERR_OTHER_MEMORY,    /**< Made with more or less memory in the console */
    STATE_FILE_ERR_CARD,            /**< The SD card can't be read or written, or is full */
} state_file_err_t;

/** @brief What a state has to fit to. */
typedef struct {
    uint32_t rom[4];                /**< As in state_header_t */
    uint32_t memory_size;           /**< Of this console */
    state_rom_file_t file;          /**< Not compared if its size is 0 */
} state_game_t;

typedef void state_progress_t (float progress);

/** @brief Look at the ROM that is loaded in cartridge memory. */
state_rom_file_t state_file_describe_rom(size_t rom_size);

/** @brief Check if there is a state in cartridge memory that has not been written to the SD card. Fills in its header. */
bool state_file_is_waiting(state_header_t *header);

/** @brief Forget the state in cartridge memory. */
void state_file_forget_waiting(void);

/**
 * @brief Write the waiting state to the SD card.
 *
 * An older file is only replaced once the new one was read back. The state stays in cartridge memory if this fails.
 *
 * @param path Its name without a folder needs 16 to 30 letters and an extension with 3 of them or more, see save_history.c.
 * @param now The time to write into it.
 * @param progress Gets a value from 0 to 1, or NULL.
 */
state_file_err_t state_file_keep(const char *path, time_t now, state_progress_t *progress);

/** @brief Read only the header. The rest may still be damaged. */
state_file_err_t state_file_look(const char *path, const state_game_t *game, state_header_t *header);

/**
 * @brief Put a state into cartridge memory and check all of it.
 *
 * Only after this returned STATE_FILE_OK may a game load it. Call it after the ROM was loaded.
 */
state_file_err_t state_file_load(const char *path, const state_game_t *game, state_header_t *header, state_progress_t *progress);

#endif // SUSPEND_STATE_FILE_H__
