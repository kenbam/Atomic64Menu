/**
 * @file cart_fill.h
 * @brief Overwrite a part of the cartridge memory with one value
 * @ingroup menu
 */

#ifndef CART_FILL_H__
#define CART_FILL_H__

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Write `value` to the cartridge memory from `start` up to `end`, and leave what is in front of `start` as it is.
 *
 * @param start Offset in the cartridge memory.
 * @param end Offset after the last byte. The memory up to the next 16 KB after it is read and written back unchanged.
 * @return false if there was no memory for it.
 */
bool cart_fill (uint32_t start, uint32_t end, uint8_t value);

#endif
