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

/** @brief Write a word to the cartridge. */
bool cart_write(uint32_t address, uint32_t value);

/** @brief Allow or forbid writing to the cartridge memory. Forbidding tries for longer. */
bool cart_set_writable(bool writable);

/** @brief Copy memory of the console to the cartridge. The address has to be a multiple of 8. Nothing of it may only be in the cache. */
bool cart_store(uint32_t memory, uint32_t address, size_t size);

/** @brief Copy cartridge memory to the console. Nothing of it may be in the cache. */
bool cart_load(uint32_t memory, uint32_t address, size_t size);

/**
 * @brief Check if the game changed its save a moment ago, or the SC64 still has to write it to the SD card.
 *
 * Games save in many steps, with controller reads in between. Also true if the SC64 doesn't answer.
 */
bool cart_is_saving(void);

/**
 * @brief Check if saves can still get to the SD card.
 *
 * Without the card, the SC64 stops writing saves and reports that nothing is left to write. A card that was
 * put back doesn't count, because the SC64 doesn't use it again until the menu starts.
 */
bool cart_has_sd_card(void);

/** @brief Put the bootloader back in place of the game, as a reset does. */
bool cart_select_menu(void);

#endif // SUSPEND_CART_H__
