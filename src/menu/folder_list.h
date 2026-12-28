/**
 * @file folder_list.h
 * @brief Reads the files of a folder, also before it is opened
 * @ingroup menu
 *
 * FatFs needs 0.1 ms for a file, so a folder of hundreds takes several frames.
 */

#ifndef FOLDER_LIST_H__
#define FOLDER_LIST_H__

#include <stdbool.h>
#include <stdint.h>

#include "menu_state.h"

#define FOLDER_ENTRIES_MAX  (16384)

/**
 * @brief Read a folder a bit further. Call it once per frame.
 *
 * @param us  How long it may take
 * @return true if there is nothing more to prepare
 */
bool folder_list_prepare (const char *path, const settings_t *settings, uint32_t us);

/**
 * @brief Read a folder, or the rest of it if it was prepared.
 *
 * @param[out] list The files in the order of the card. The caller owns it. NULL if there are none.
 * @return false if the card can't be read or memory is full.
 */
bool folder_list_read (const char *path, const settings_t *settings, entry_t **list, name_block_t **names, int32_t *count);

/** @brief Whether the last folder_list_read() failed because of the memory, or because there are too many files. */
bool folder_list_had_no_memory (void);

/** @brief How many files a folder had when it was read last. -1 if that was too long ago, or never. */
int32_t folder_list_get_count (const char *path);

/** @brief Drop what was prepared. Call it when files on the card may have changed. */
void folder_list_forget (void);

#endif
