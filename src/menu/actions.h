/**
 * @file actions.h
 * @brief Menu Actions
 * @ingroup menu 
 */

#ifndef ACTIONS_H__
#define ACTIONS_H__

#include "menu_state.h"

/**
 * @brief Initialize the actions module.
 */
void actions_init (void);

/**
 * @brief Update the actions based on the current menu state.
 * 
 * @param menu Pointer to the menu structure.
 */
void actions_update (menu_t *menu);

/** @brief Check if anything was pressed in this frame. */
bool actions_any (const menu_t *menu);

/** @brief Whether a direction is held that has not repeated yet. */
bool actions_will_repeat (void);

/** @brief Forget what is pressed now, also while it stays down. Other buttons work at once. */
void actions_ignore_until_released (menu_t *menu);

#endif /* ACTIONS_H__ */
