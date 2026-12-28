/**
 * @file cart_memory.h
 * @brief Who may write to the memory of the cartridge
 * @ingroup flashcart
 *
 * After a game was suspended, the only copy of the player's place is in this memory when the menu starts. So nobody may write there
 * until the menu knows that nothing waits, or has it on the SD card. All ways to write there ask cart_memory_may_write().
 */

#ifndef CART_MEMORY_H__
#define CART_MEMORY_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief True from the start of the menu until cart_memory_release(). */
bool cart_memory_is_kept (void);

/** @brief Nothing waits there any more. Only the code that looks for a suspended game may call this. */
void cart_memory_release (void);

/** @brief Ask before writing to these addresses, whichever way. */
bool cart_memory_may_write (uint32_t address, size_t size);

#endif // CART_MEMORY_H__
