/**
 * @file rom_byte_order.h
 * @brief ROM files come in three byte orders
 * @ingroup menu
 */

#ifndef ROM_BYTE_ORDER_H__
#define ROM_BYTE_ORDER_H__

#include <stddef.h>
#include <stdint.h>

/** @brief Bring the first bytes of a ROM file into the order of the console. `size` is a multiple of 4. */
void rom_byte_order_fix (uint8_t *start, size_t size);

#endif
