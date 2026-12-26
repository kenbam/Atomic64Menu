/**
 * @file cart.h
 * @brief Cartridge access of the panel. The SC64 has to be unlocked.
 * @ingroup suspend
 */

#ifndef SUSPEND_CART_H__
#define SUSPEND_CART_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Read a word from the cartridge. Gives 0 if the bus stays busy. */
uint32_t cart_read(uint32_t address);

/** @brief Copy lines of the picture to the cartridge memory above the game. */
bool cart_store_screen(uint32_t memory, size_t size);

/** @brief Copy the lines back. */
void cart_load_screen(uint32_t memory, size_t size);

/** @brief Wait until the SC64 has written the saved game to the SD card. */
bool cart_wait_for_save(void);

/** @brief Put the bootloader back in place of the game, as a reset does. */
bool cart_select_menu(void);

#endif // SUSPEND_CART_H__
