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

#include "fs.h"

/** @brief Open "<path>.tmp" for writing, and for reading it back. Returns NULL on error. */
FILE *safe_file_open (const char *path);

/** @brief Close the file and swap it in. On failure the old file is kept and false is returned. */
bool safe_file_commit (FILE *f, const char *path);

/** @brief The two halves of safe_file_commit(), for a menu that goes on in between. */
bool safe_file_close (FILE *f, const char *path);
bool safe_file_replace (const char *path);

/** @brief Close the file and throw it away. */
void safe_file_discard (FILE *f, const char *path);

/** @brief Put back a finished "<path>.tmp" if power was lost before it could be swapped in. Returns true if it did. */
bool safe_file_recover (const char *path);

/**
 * @brief Put back a finished "<path>.tmp" as safe_file_recover() does, and look for the file.
 *
 * @param size Gets the size of the file. Can be NULL.
 * @param leftover Set if there is a "<path>.tmp" next to a file with contents. It is older or was never wanted. Can be NULL.
 * @return FILE_MISSING only if it is certain that neither of the two has the contents.
 */
file_state_t safe_file_check (const char *path, int64_t *size, bool *leftover);

/** @brief As safe_file_check(), for a new file that has another name than "<path>.tmp". */
file_state_t safe_file_check_from (const char *tmp_path, const char *path);

/**
 * @brief As safe_file_check(), for a file that is only read, or changed in place.
 *
 * After a power cut on exFAT, half an entry in the folder makes each search for a missing file fail, also the one for the
 * leftover. The file itself can still be used then.
 *
 * @param needed With fewer bytes than this, the result is that of safe_file_check().
 */
file_state_t safe_file_check_in_place (const char *path, int64_t *size, int64_t needed);

/** @brief Delete the file and any leftover "<path>.tmp" that would bring it back. */
void safe_file_remove (const char *path);

#endif
