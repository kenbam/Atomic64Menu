/**
 * @file player_tile.h
 * @brief A player as a colored tile with a large first letter
 * @ingroup menu
 */

#ifndef PLAYER_TILE_H__
#define PLAYER_TILE_H__

#include <stdbool.h>

#define PLAYER_TILE_WIDTH           (128)
#define PLAYER_TILE_HEIGHT          (112)
#define PLAYER_TILE_HEIGHT_SMALL    (84)

/** @brief For a tile that adds a player */
#define PLAYER_TILE_NEW             (-1)

/**
 * @brief Draw a tile.
 *
 * @param color See player_t, or PLAYER_TILE_NEW.
 * @param name Can be empty.
 * @param is_named Whether the name is drawn too, or only its first letter.
 */
void player_tile_draw (int x, int y, int height, int color, const char *name, bool is_named, bool selected);

/** @brief For a look: the first letter of a name, with this middle, made of blocks of this size. 5 blocks wide and 7 high. */
void player_letter_draw (int x, int y, int block, const char *name, bool is_new);

#endif
