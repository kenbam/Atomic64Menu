/**
 * @file manual_cache.h
 * @brief Keeps the parts of a manual in memory that are on the screen or come next
 * @ingroup menu
 *
 * A picture is loaded in bands of some lines, in the background. The viewer tells in every frame what it wants, in order of
 * importance. What it no longer wants gives way.
 */

#ifndef MANUAL_CACHE_H__
#define MANUAL_CACHE_H__

#include <stdbool.h>
#include <stdint.h>

#include "manual_file.h"

#define MANUAL_BANDS_MAX    (128)    /**< Of one picture */

typedef enum {
    MANUAL_NEEDED,      /**< On the screen: everything else gives way */
    MANUAL_KEEP,        /**< Still on the screen, but not worth loading */
    MANUAL_LATER,       /**< Load it if there is memory */
} manual_want_t;

typedef enum {
    MANUAL_CACHE_OK,
    MANUAL_CACHE_UNREADABLE,    /**< Something that is needed can't be read, after some tries */
    MANUAL_CACHE_NO_MEMORY,     /**< Something that is needed doesn't fit */
} manual_cache_state_t;

/** @brief The manual was opened, or is about to be closed. */
void manual_cache_clear (void);

/** @brief Lines per band of a picture. */
int manual_cache_band_height (const manual_picture_t *picture);

/**
 * @brief Without an Expansion Pak: free what is not on the screen, and take the memory for the pictures while it is in large pieces.
 *
 * Later there may be enough of it, but only in small pieces. Call it before the first picture, and look_made_room() at the end.
 *
 * @return How many lines fit, if they start with a band.
 */
int manual_cache_reserve (int lines);

/** @brief Start the list for this frame. */
void manual_cache_begin (void);

/** @brief The last frame is drawn again as it was, so its bands are still in use. Call it after manual_cache_begin(). */
void manual_cache_draw_again (void);

/** @brief Add some lines of a picture. Returns true if all of them are there. */
bool manual_cache_want (int sheet, manual_part_t part, int first_line, int last_line, manual_want_t want);

/** @brief Load the next part of what is wanted. Call it last in a frame, because everything else that needs the card waits for it. */
manual_cache_state_t manual_cache_poll (void);

/** @brief Continue the read that is running, but start no other one. Between two frames it saves waiting for the next. */
void manual_cache_continue (void);

/** @brief Try to read again what failed. */
void manual_cache_retry (void);

/**
 * @brief Get a band to draw it now.
 *
 * @param serial Changes when the memory gets other pixels.
 * @return The pixels, or NULL if they are not there.
 */
void *manual_cache_get (int sheet, manual_part_t part, int band, uint32_t *serial);

#endif /* MANUAL_CACHE_H__ */
