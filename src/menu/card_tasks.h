/**
 * @file card_tasks.h
 * @brief What the main loop does with the SD card beside the open view
 * @ingroup menu
 */

#ifndef CARD_TASKS_H__
#define CARD_TASKS_H__

#include "menu_state.h"

/**
 * @brief Notice a card that stopped working, and show the page about it. Call it first in every frame.
 *
 * The only one in the main loop that asks sector_cache_card_is_dead(), because that forgets the failure. All others look at menu->fault.
 */
void card_tasks_watch (menu_t *menu);

/** @brief A few words about weak power or a full card, once per start. */
void card_tasks_tell_about_power_and_space (void);

/**
 * @brief Look for new games while the player looks at a list, or at the screensaver over it.
 *
 * @param has_time There are at least some milliseconds left in this frame
 * @param has_much_time And enough for the music as well
 */
void card_tasks_look_for_games (menu_t *menu, bool has_time, bool has_much_time);

/** @brief Get the packs with boxes ready, see pack_ahead.h. Call it when there are at least some milliseconds left in the frame. */
void card_tasks_go_through_packs (menu_t *menu);

#endif /* CARD_TASKS_H__ */
