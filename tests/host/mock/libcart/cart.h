#ifndef MOCK_LIBCART_H
#define MOCK_LIBCART_H

#include <stdint.h>

/* No test writes from cartridge memory to the card with this one. */
#define CART_SC 3
static __attribute__((unused)) int cart_type = CART_SC;
static inline int sc_card_wr_cart (uint32_t cart, uint32_t lba, uint32_t count) { return -1; }

#endif
