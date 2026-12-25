/**
 * @file emulator_save.h
 * @brief Grow emulator saves made for a smaller save type
 * @ingroup menu
 */

#ifndef EMULATOR_SAVE_H__
#define EMULATOR_SAVE_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Make an emulator save at least as large as the emulator's save type needs.
 *
 * A smaller file is backed up to "<path>.bak" and then extended with 0xFF.
 * A missing, matching or larger file is left alone.
 *
 * @param path Path to the save file.
 * @param size Size the save type needs.
 * @return true if the file can be loaded or doesn't exist, false if it couldn't be backed up or extended.
 */
bool emulator_save_grow (const char *path, size_t size);

#endif
