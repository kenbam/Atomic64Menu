/**
 * @file launch_record.h
 * @brief Writes down that a game starts
 * @ingroup menu
 */

#ifndef LAUNCH_RECORD_H__
#define LAUNCH_RECORD_H__

#include "menu_state.h"

#define LAUNCH_RECORD_PROBLEM   "The menu can't save that you play this game, or for how long.\n\nThe SD card may be full or write-protected."

/**
 * @brief Add a loaded game to the history and start to count its time.
 *
 * Tries again for a few seconds. If that doesn't help, it returns false once, for LAUNCH_RECORD_PROBLEM and the question whether to start anyway.
 * The caller then has to treat the start as failed.
 *
 * @param other The cartridge game of a disk, or NULL.
 */
bool launch_record (menu_t *menu, path_t *game, path_t *other, bookkeeping_item_types_t type);

#endif
