/**
 * @file menu_start.h
 * @brief Starts the menu from inside a game
 * @ingroup suspend
 */

#ifndef SUSPEND_MENU_START_H__
#define SUSPEND_MENU_START_H__

#include <stdint.h>

/**
 * @brief Stop the game for good and start what is at the beginning of the cartridge.
 *
 * @param tv_type What the console is, a boot_tv_type_t.
 */
__attribute__((noreturn)) void menu_start(uint32_t tv_type);

#endif // SUSPEND_MENU_START_H__
