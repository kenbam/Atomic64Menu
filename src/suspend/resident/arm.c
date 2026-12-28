/**
 * @file arm.c
 * @brief Tells the exception handler of the game that a state is wanted
 * @ingroup suspend
 */

#include "arm.h"
#include "cart.h"
#include "layout.h"

extern volatile uint32_t suspend_mode, suspend_tries, suspend_moments;


/** The words are only written to the cache, transfer in stub.S takes care of that. */
static void change_stub (bool armed) {
    uint32_t change = GUARD_CART_ADDRESS + GUARD_ARM_OFFSET;
    for (int i = 0; i < GUARD_ARM_WORDS; i += 3, change += 3 * sizeof(uint32_t)) {
        uint32_t *code = (uint32_t *) (cart_read(change));
        *code = cart_read(change + ((armed ? 1 : 2) * sizeof(uint32_t)));
    }
}

void arm (uint32_t mode, uint32_t tries) {
    suspend_mode = mode;
    suspend_tries = tries;
    suspend_moments = PAK_QUIET_FRAMES;
    change_stub(true);
}

void disarm (void) {
    suspend_mode = MODE_PANEL;
    change_stub(false);
}
