/**
 * @file library_check.h
 * @brief Which games of the library are still on the card
 * @ingroup menu
 *
 * Goes through the folders of the library a few files at a time, while the menu has nothing else to do.
 */

#ifndef LIBRARY_CHECK_H__
#define LIBRARY_CHECK_H__

#include <stdbool.h>

/** @brief Check for about 2 ms. After a read error of the library, read the rest of it first. Returns true when there is nothing left to check. */
bool library_check_poll (void);

/** @brief The game is not on the card. False as long as that is not known. */
bool library_check_is_missing (int game);

/** @brief Tell that the file at a path is gone. */
void library_check_set_missing (const char *path);

/** @brief Tell that a file was added. */
void library_check_set_there (const char *path);

/** @brief Number of games that are missing. When it changes, look again at lists of games. */
int library_check_missing_count (void);

#endif /* LIBRARY_CHECK_H__ */
