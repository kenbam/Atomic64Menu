#ifndef MOCK_LIBCART_H
#define MOCK_LIBCART_H

#include <stdint.h>

/* No test writes from cartridge memory to the card with this one. */
static inline int cart_card_wr_cart (uint32_t cart, uint32_t lba, uint32_t count) { return -1; }

#endif
