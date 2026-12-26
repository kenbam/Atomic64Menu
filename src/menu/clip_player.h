/**
 * @file clip_player.h
 * @brief Plays a short silent video of a game in place of its box art
 * @ingroup menu
 *
 * tools/previews/make_previews.py makes the files on a PC.
 */

#ifndef CLIP_PLAYER_H__
#define CLIP_PLAYER_H__

#include <stdbool.h>
#include <stdint.h>

/** @brief Open the clip of a game, if there is one. It starts after a moment, and takes turns with the box art. */
void clip_player_open (const char *storage_prefix, uint64_t check_code);

/** @brief Show the box art again and start over. */
void clip_player_restart (void);

/** @brief Load the next frames and show the one that is due. Call it between frames, it reads the SD card. */
void clip_player_poll (void);

/** @brief Draw the clip in the middle of a rectangle, or nothing while the box art has its turn. */
void clip_player_draw (int x, int y, int width, int height);

/** @brief Close the file and free the memory. */
void clip_player_close (void);

#endif /* CLIP_PLAYER_H__ */
