/**
 * @file poster_art.h
 * @brief Large, turned pictures for Poster
 * @ingroup menu
 */

#ifndef POSTER_ART_H__
#define POSTER_ART_H__

#include "look_table.h"

/**
 * @brief Draw a cover, turned around its middle, which is x and y.
 *
 * @param stays Make a picture with twice as many pixels from it, a piece in each frame, and use that
 *              one when it is ready. Only for one cover in a frame.
 * @param has_time False while there is a lot to do: the pieces have to wait.
 */
void poster_picture (const surface_t *cover, bool stays, bool has_time, float x, float y, float w, float h, float angle);

/** @brief Give the memory back. The RDP has to be done with it. */
void poster_art_free (void);

#endif /* POSTER_ART_H__ */
