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
 * Only after own_background_recover() returned true, and once more if this returns false.
 *
 * @param file The picture in use.
 * @param folder The pictures one can choose.
 * @return false if the file is still in its place. True if it was moved or there was none.
 */
bool own_background_move (const char *file, const char *folder);

/** @brief Where a new picture is written, before it takes the place of the one in use. Zeros go first, and its header last. */
void own_background_new_path (const char *file, char path[256]);

/**
 * @brief Put the new picture, which is complete, in the place of the one in use.
 *
 * Losing power at any time leaves one of them, if own_background_recover() is called at the next start.
 *
 * @param file The picture in use.
 * @param folder The pictures one can choose.
 * @param keep Move the old one there. Otherwise it is deleted.
 * @param save_name Saves the name of the new one in the settings, or no name before it is in its place. False if it can't.
 * @return false if the new one is not in its place.
 */
bool own_background_swap (const char *file, const char *folder, bool keep, bool (*save_name) (void *arg, bool is_new), void *arg);

/**
 * @brief Finish or undo a swap or a move that was cut short. Call it when the menu starts, and before each of them.
 *
 * @return false if the card can't be read or written. Then change nothing: two names can lead to the same data.
 */
bool own_background_recover (const char *file, const char *folder);

#endif
