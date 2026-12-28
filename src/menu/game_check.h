/**
 * @file game_check.h
 * @brief Which games of a list are still on the card, and which emulated ones have a picture next to them
 * @ingroup menu
 *
 * They don't have to be in the library. Reads their folders a few files at a time.
 */

#ifndef GAME_CHECK_H__
#define GAME_CHECK_H__

#include <stdbool.h>

typedef enum {
    PICTURE_LATER,          /**< The folder was not read yet */
    PICTURE_POSSIBLE,
    PICTURE_NONE,
} game_picture_t;

/** @brief Check this game too. Returns a number for game_check_is_missing(), or -1 if there are too many. */
int game_check_add (const char *path);

/** @brief The same only for game_check_get_picture(). These have fewer places, so that a playlist leaves enough for history and playtime. */
int game_check_add_picture (const char *path);

/** @brief Check for about 2 ms. Returns true when there is nothing left to check. */
bool game_check_poll (void);

/** @brief The game is not where it was. False as long as that is not known, or when the card can't be read. */
bool game_check_is_missing (int number);

/** @brief Whether there is a NAME.png, or its .nimg, for an emulated game. Possible if the folder can't tell. */
game_picture_t game_check_get_picture (int number);

/** @brief The card could not be read, and the next try is only in a few seconds. */
bool game_check_is_failing (void);

/** @brief Check all of them again. Call it when files on the card have changed. */
void game_check_forget (void);

#endif /* GAME_CHECK_H__ */
