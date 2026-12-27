/**
 * @file cover_wait.h
 * @brief How long the place of a cover stays empty before the name of the game is drawn there
 * @ingroup menu
 */

#ifndef COVER_WAIT_H__
#define COVER_WAIT_H__

#include <stdbool.h>

/** @brief Call it once per frame. `is_slow` while covers are missing and none has arrived. */
void cover_wait_step (bool is_slow, float dt);

/**
 * @brief Call it for each game on the screen whose cover isn't there, in every frame.
 *
 * @param can_come False if there is none, or it can't be read
 * @return false to draw the name. It stays until the cover is there, also if others arrive before.
 */
bool cover_wait (int game, bool can_come);

#endif /* COVER_WAIT_H__ */
