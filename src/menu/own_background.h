/**
 * @file own_background.h
 * @brief Keeps a background picture when another one takes its place
 * @ingroup menu
 */

#ifndef OWN_BACKGROUND_H__
#define OWN_BACKGROUND_H__

#include <stdbool.h>

#define OWN_BACKGROUND_EXTENSION    ".background"

/**
 * @brief Move the picture in use to the pictures one can choose, as "Your own". Never replaces a file.
 *
 * @param file The picture in use.
 * @param folder The pictures one can choose.
 * @return false if the file is still in its place. True if it was moved or there was none.
 */
bool own_background_move (const char *file, const char *folder);

#endif
