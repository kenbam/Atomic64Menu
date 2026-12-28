// Nothing may write over a suspended game that waits in the memory of the cartridge.
#include <assert.h>

#include "flashcart/cart_memory.c"

int main (void) {
    // Before anybody looked for one
    assert(cart_memory_is_kept());
    assert(!cart_memory_may_write(STATE_CART_ADDRESS, 4));
    assert(!cart_memory_may_write(STATE_CART_END - 4, 4));
    assert(!cart_memory_may_write(STATE_CART_ADDRESS - 4, 8));
    assert(!cart_memory_may_write(0x10000000, 0x4000000));
    assert(!cart_memory_may_write(0xB0000000 | STATE_CART_ADDRESS, 4));     // As the CPU sees it
    // Everything around it
    assert(cart_memory_may_write(0x10000000, STATE_CART_ADDRESS - 0x10000000));
    assert(cart_memory_may_write(STATE_CART_END, 4));
    assert(cart_memory_may_write(SAVE_CART_ADDRESS, 0x20000));

    cart_memory_release();
    assert(!cart_memory_is_kept());
    assert(cart_memory_may_write(0x10000000, 0x4000000));
    return 0;
}
