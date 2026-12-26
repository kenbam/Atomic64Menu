/**
 * @file menu.h
 * @brief Menu Subsystem
 * @ingroup menu
 */

#ifndef MENU_H__
#define MENU_H__

#include "boot/boot.h"
#include "menu_state.h"

/**
 * @brief Runs the menu subsystem.
 *
 * This function initializes and runs the menu subsystem using the provided
 * boot parameters.
 *
 * @param boot_params A pointer to the boot parameters.
 */
void menu_run(boot_params_t *boot_params);

/** @brief Use the settings that change the look or the sound, after they were loaded or reset. */
void menu_apply_settings(menu_t *menu);

/** @brief True for the screens with the row of tabs. */
bool menu_is_tab(menu_mode_t mode);

/** @brief False if this frame already did a lot. What can wait, like preparing the next page, is for another frame then. */
bool menu_frame_has_time(void);

#endif // MENU_H__
