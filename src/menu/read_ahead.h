/**
 * @file read_ahead.h
 * @brief Reads a directory before a file in it is needed
 * @ingroup menu
 */

#ifndef READ_AHEAD_H__
#define READ_AHEAD_H__

#include <stdbool.h>

/** @brief Read the directory of a file a bit further. Returns true when it was read, or can't be. */
bool read_ahead_directory (const char *file_path);

#endif
