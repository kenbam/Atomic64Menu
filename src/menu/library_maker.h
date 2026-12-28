/**
 * @file library_maker.h
 * @brief Adds new games to the library, and writes it to the card
 * @ingroup menu
 *
 * What to say about a game comes from menu/games.idx, which tools/library/games_index.py makes for all known games.
 * tools/library/make_library_index.py makes the same list on a PC, and tests/host/fat/test_make_list.py compares the two.
 */

#ifndef LIBRARY_MAKER_H__
#define LIBRARY_MAKER_H__

#include <stdbool.h>
#include <stdint.h>

#include "menu_paths.h"
#include "utils/fs.h"

#define LIBRARY_GAMES_FILE  MENU_DIR "/games.idx"

typedef enum {
    LIBRARY_MAKER_IDLE,         /**< Nothing left to do */
    LIBRARY_MAKER_GOES_ON,
    LIBRARY_MAKER_NEXT_FRAME,   /**< It used the card, so the rest of the frame belongs to others */
} library_maker_state_t;

/** @brief Start, or start again. */
void library_maker_start (const char *storage_prefix);

/**
 * @brief A game file was found on the card. If it is new, or not the one in the library, library_maker_step() adds it.
 *
 * @param path From the root of the card
 * @param directory The directory it is in, right after directory_next(). It has to stay there until the maker is idle.
 */
void library_maker_found (const char *path, const directory_t *directory);

/** @brief Work for a short time. */
library_maker_state_t library_maker_step (void);

/** @brief All files were found. Find the versions of each game and what is like it, and write the file if there is something new. */
void library_maker_finish (void);

/** @brief There are games in the library that are not on the card any more. */
void library_maker_leave_out_missing (void);

/** @brief Stop, and give back the memory. What is not written yet is written after the next start. */
void library_maker_stop (void);

/** @brief Number of games it added. */
int library_maker_get_new_count (void);

/** @brief Whether games did not fit into the library or into memory. */
bool library_maker_has_left_out (void);

#endif /* LIBRARY_MAKER_H__ */
