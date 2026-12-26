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

#endif // MENU_H__
