/**
 * @file blank_save.h
 * @brief The save file of a game that has not saved yet
 * @ingroup utils
 */

#ifndef UTILS_BLANK_SAVE_H__
#define UTILS_BLANK_SAVE_H__

#include <stdbool.h>
#include <stddef.h>

/** @brief Returns true if the file could be read to its end and only has 0xFF. An empty file counts too. */
bool blank_save_is (const char *path);

/**
 * @brief Make sure that there is a save file with this size.
 *
 * Makes one with only 0xFF if there is none. After a power cut or an error of the card it can be too short.
 * It is made again then, but a file with anything other than 0xFF is never changed.
 *
 * @return false if the file has another size, can't be read or can't be made.
 */
bool blank_save_make_if_missing (const char *path, size_t size);

#endif
