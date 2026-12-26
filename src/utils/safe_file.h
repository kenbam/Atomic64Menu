/**
 * @file safe_file.h
 * @brief Replace a file without losing the old one if power fails or the card is full
 * @ingroup utils
 *
 * New contents go to "<path>.tmp" and only replace the file once they are fully written.
 */

#ifndef UTILS_SAFE_FILE_H__
#define UTILS_SAFE_FILE_H__

#include <stdbool.h>
#include <stdio.h>

/** @brief Open "<path>.tmp" for writing. Returns NULL on error. */
FILE *safe_file_open (const char *path);

/** @brief Close the file and swap it in. On failure the old file is kept and false is returned. */
bool safe_file_commit (FILE *f, const char *path);

/** @brief Close the file and throw it away. */
void safe_file_discard (FILE *f, const char *path);

/** @brief Put back a finished "<path>.tmp" if power was lost before it could be swapped in. Returns true if it did. */
bool safe_file_recover (const char *path);

/** @brief Delete the file and any leftover "<path>.tmp" that would bring it back. */
void safe_file_remove (const char *path);

#endif
