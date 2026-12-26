/**
 * @file background_read.h
 * @brief Reads from the SD card that go on while the menu does something else
 * @ingroup flashcart
 *
 * Only the SC64 can do this. There is one read at a time. Any other access to the card waits for its end,
 * see background_read_make_way().
 */

#ifndef BACKGROUND_READ_H__
#define BACKGROUND_READ_H__

#include <stdbool.h>
#include <stdint.h>

/** Largest background_read_copy(), from the first to the last sector it needs. */
#define BACKGROUND_READ_COPY_SIZE   (128 * 1024)

typedef enum {
    BACKGROUND_READ_IDLE,
    BACKGROUND_READ_RUNNING,
    BACKGROUND_READ_DONE,
    BACKGROUND_READ_FAILED,
} background_read_state_t;

/** One read. Set it to 0 before the first use, and cancel it before its memory goes away. */
typedef struct {
    background_read_state_t state;
    bool copying;       /**< From cartridge memory to RDRAM */
    void *out;          /**< NULL if it stays in cartridge memory */
    void *address;
    uint32_t size;
} background_read_t;

/** @brief Allow background reads. `memory` is a PI address with BACKGROUND_READ_COPY_SIZE bytes, or NULL to stop the current read, which is idle then, and allow no more. */
void background_read_use_cart_memory (void *memory);

bool background_read_is_available (void);

/**
 * @brief Read sectors into cartridge memory.
 *
 * This is for what may be needed later, so it steps back when something else needs the card.
 *
 * @param address PI address. What is there can change until the read is done, also after it was canceled.
 * @param byte_swap Swap the bytes of each half word.
 * @return false if it has to wait. Try again in the next frame.
 */
bool background_read_start (background_read_t *read, uint32_t sector, uint32_t count, void *address, bool byte_swap);

/**
 * @brief Read a part of some sectors into RDRAM.
 *
 * @param skip Bytes to leave out at the start of the first sector, an even number.
 * @param out Aligned to 16 bytes. The CPU must not use this memory before the read is done.
 * @return false if it has to wait. Try again in the next frame.
 */
bool background_read_copy (background_read_t *read, uint32_t sector, uint32_t skip, uint32_t size, void *out);

/** @brief Continue a read. Never waits. */
background_read_state_t background_read_poll (background_read_t *read);

/** @brief Forget a read. Its memory in RDRAM can be freed then. */
void background_read_cancel (background_read_t *read);

/** @brief Wait until the card and the bus are free. Call it before each command that doesn't go through sc64_ll. */
void background_read_make_way (void);

/** @brief Whether a command would have to wait. */
bool background_read_is_busy (void);

#endif /* BACKGROUND_READ_H__ */
