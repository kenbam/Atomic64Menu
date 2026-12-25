/**
 * @file ini_file.h
 * @brief Load and save ini files
 * @ingroup utils
 *
 * mini.c crashes on a line without "=" and reports success when the card is full.
 */

#ifndef UTILS_INI_FILE_H__
#define UTILS_INI_FILE_H__

#include <stdbool.h>
#include <mini.c/src/mini.h>

/** @brief Load an ini file. Returns NULL if it doesn't exist or can't be read. */
mini_t *ini_load (const char *path);

/** @brief Load an ini file, or return an empty one if it can't be loaded. */
mini_t *ini_load_or_create (const char *path);

/** @brief Save to the path the ini was loaded from. On failure the old file is kept. */
bool ini_save (const mini_t *ini);

#endif
