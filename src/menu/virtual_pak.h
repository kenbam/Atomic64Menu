/**
 * @file virtual_pak.h
 * @brief Controller Paks kept on the SD card, up to four for each game
 * @ingroup menu
 *
 * A game can only use a real pak. Before it starts, the contents of the pak in controller 1 go to
 * the SD card and the virtual pak takes their place. Back in the menu they change places again.
 */

#ifndef VIRTUAL_PAK_H__
#define VIRTUAL_PAK_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "menu_state.h"
#include "pak_io.h"

#define VIRTUAL_PAK_COUNT           (4)
#define VIRTUAL_PAK_TITLE_LENGTH    (96)

/** @brief A virtual pak on the SD card. */
typedef struct {
    char game_id[ROM_STABLE_ID_LENGTH];
    char title[VIRTUAL_PAK_TITLE_LENGTH];   /**< Name of the game */
    uint8_t number;                         /**< 1 to VIRTUAL_PAK_COUNT */
} virtual_pak_entry_t;

/** @brief Set up what all players share: the session and the backup of the real pak. Call once at startup. */
void virtual_pak_init (const char *storage_prefix);

/** @brief Set the folder with the virtual paks. Each player has another one. A session keeps the path of its own pak. */
void virtual_pak_use_folder (const char *path);

/** @brief Check if a real pak still holds a virtual one. entry can be NULL. */
bool virtual_pak_is_pending (virtual_pak_entry_t *entry);

/**
 * @brief Save the virtual pak and put the player's own saves back.
 *
 * It finds the pak in any controller. After a failure or a power cut it can be called again.
 * If no pak has the marker, it selects the first bank of those that are in, once for each controller, and looks again.
 *
 * @param now For the name of a file, if the game left the pak damaged.
 */
pak_err_t virtual_pak_finish (time_t now, pak_progress_t progress);

/** @brief Let the next virtual_pak_finish() select the first bank of all paks once more, because the player asked for it. */
void virtual_pak_look_again (void);

/**
 * @brief Stop waiting for a pak. The player's own saves become a normal backup.
 *
 * @param path Set to the path of that backup, or empty if there was none.
 */
pak_err_t virtual_pak_give_up (time_t now, char *path, size_t path_length);

/**
 * @brief Finish before something starts that doesn't use virtual paks, so that it can't write on a pak that holds one.
 *
 * A pak that isn't here can't be harmed, so that is no error.
 */
pak_err_t virtual_pak_finish_before_launch (time_t now, pak_progress_t progress);

/** @brief Get the paks ready for the game that is about to start. */
pak_err_t virtual_pak_prepare_launch (menu_t *menu, pak_progress_t progress);

/** @brief Check if the first block of a pak says that it holds a virtual pak. */
bool virtual_pak_owns_label (const uint8_t *label);

/** @brief Describe the setting of the selected game. */
void virtual_pak_describe (menu_t *menu, char *out, size_t out_len);

/** @brief Find the name of a game by its ID, for a virtual pak without one. Returns false if it is not known. */
typedef bool (*virtual_pak_find_title_t) (const char *game_id, char *title, size_t size);

/**
 * @brief List all virtual paks, sorted by title.
 *
 * @param entries Set to the list, to free after use.
 * @param find_title For a game whose name is not next to the pak, or NULL.
 * @param progress Called for each game, or NULL.
 * @return int Length of the list, or -1 if there was not enough memory.
 */
int virtual_pak_list (virtual_pak_entry_t **entries, virtual_pak_find_title_t find_title, pak_progress_t progress);

/** @brief Get the path of the file. */
void virtual_pak_get_path (const virtual_pak_entry_t *entry, char *path, size_t path_length);

/** @brief Delete a virtual pak. */
bool virtual_pak_delete (const virtual_pak_entry_t *entry);

#endif
