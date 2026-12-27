/**
 * @file library_check.h
 * @brief Compares the library with the games on the card
 * @ingroup menu
 *
 * Goes through all folders of the card each time the menu starts, a few files at a time, while there is nothing else to do.
 * library_maker.c adds what is new. What is gone doesn't show up any more.
 */

#ifndef LIBRARY_CHECK_H__
#define LIBRARY_CHECK_H__

#include <stdbool.h>
#include <stddef.h>

void library_check_init (const char *storage_prefix);

/**
 * @brief Go on for a few ms. After a read error of the library, read the rest of it first.
 *
 * @param slowly Music is playing. Decoding it can take more than half of the time.
 * @return true when there is nothing to do
 */
bool library_check_poll (bool slowly);

/** @brief Give back the memory. The next poll starts to look again. */
void library_check_pause (void);

/** @brief Stop until the menu starts again, because a game starts or the card doesn't work. */
void library_check_stop (void);

/** @brief What the check is doing. Returns false when there is nothing to say, as long as there are no new games. */
bool library_check_get_progress (char *out, size_t size);

/** @brief Whether there are games that did not fit into the list. */
bool library_check_has_left_out (void);

/** @brief If the list is empty because something went wrong, says what and what to do. Otherwise NULL. */
const char *library_check_why_empty (void);

/** @brief What the check has found, once. Returns false when there is nothing to say. */
bool library_check_take_result (char *out, size_t size);

/** @brief The game is not on the card. False as long as that is not known. */
bool library_check_is_missing (int game);

/** @brief Whether it can leave the file as well, because the whole card was read and it is nowhere. */
bool library_check_is_gone (int game);

/** @brief Tell that the file at a path is gone. */
void library_check_set_missing (const char *path);

/** @brief Tell that a file was added. */
void library_check_set_there (const char *path);

/** @brief Number of games that are missing. When it changes, look again at lists of games. */
int library_check_missing_count (void);

#endif /* LIBRARY_CHECK_H__ */
