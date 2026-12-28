/**
 * @file rom_byte_order.c
 * @brief ROM files come in three byte orders
 * @ingroup menu
 */

#include <string.h>

#include "rom_byte_order.h"

void rom_byte_order_fix (uint8_t *start, size_t size) {
    // Where each byte is in a group of four. The console has 80 37 12 40 at the start.
    int order = memcmp(start, (uint8_t[]) { 0x40, 0x12, 0x37, 0x80 }, 4) == 0 ? 3 : memcmp(start, (uint8_t[]) { 0x37, 0x80, 0x40, 0x12 }, 4) == 0 ? 1 : 0;
    for (size_t i = 0; order && i < size; i += 4) {
        uint8_t bytes[4];
        memcpy(bytes, &start[i], sizeof(bytes));
        for (int k = 0; k < 4; k++) {
            start[i + k] = bytes[k ^ order];
        }
    }
}
