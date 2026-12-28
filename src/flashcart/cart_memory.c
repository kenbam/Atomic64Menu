/**
 * @file cart_memory.c
 * @brief Who may write to the memory of the cartridge
 * @ingroup flashcart
 */

#include "cart_memory.h"
#include "suspend/resident/layout.h"

#define PI_ADDRESS_MASK     (0x1FFFFFFF)

// Not only after somebody found a suspended game, so a write that comes too early can't destroy it.
static bool is_kept = true;

bool cart_memory_is_kept (void) {
    return is_kept;
}

void cart_memory_release (void) {
    is_kept = false;
}

bool cart_memory_may_write (uint32_t address, size_t size) {
    uint32_t start = address & PI_ADDRESS_MASK;
    return !is_kept || (start >= STATE_CART_END) || (start + size <= STATE_CART_ADDRESS);
}
