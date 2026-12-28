/**
 * @file card_space.h
 * @brief How much of the SD card is free
 * @ingroup menu
 */

#ifndef CARD_SPACE_H__
#define CARD_SPACE_H__

#include <stdbool.h>
#include <stdint.h>

/** Free bytes below which the card is nearly full, or full */
#define CARD_SPACE_LOW      (100 * 1024 * 1024)
#define CARD_SPACE_FULL     (1024 * 1024)

typedef enum {
    CARD_SPACE_COUNTING,
    CARD_SPACE_KNOWN,
    CARD_SPACE_FAILED,
} card_space_t;

/**
 * @brief Find out what is free, a few milliseconds at a time.
 *
 * A FAT32 card has the number written down. It can be wrong, so this counts once and remembers the difference.
 * It counts again after a week, after files were copied, and before it says that the card is nearly full.
 * If it doesn't count, it only looks for the next place with room, so that writing a file doesn't have to.
 * exFAT has no such number. The bits that this counts are 1 MB at most for the usual cluster sizes.
 *
 * @return whether it read from the card
 */
bool card_space_poll (void);

/** @brief Whether it is not done. Until then, writing a file can stop the menu for a second. */
bool card_space_is_looking (void);

/** @brief Give back the memory until the next poll. */
void card_space_pause (void);

/** @brief After the card stopped and answers again. */
void card_space_start_again (void);

/** @brief In bytes, once it is known. As of the start of the menu. */
card_space_t card_space_get (uint64_t *free_size, uint64_t *total_size);

/** @brief Whether the card is nearly full. True once per start. */
bool card_space_take_low (void);

#endif
