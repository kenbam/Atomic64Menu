/**
 * @file save_copy.h
 * @brief Copy the save of one player for another one
 * @ingroup menu
 */

#ifndef SAVE_COPY_H__
#define SAVE_COPY_H__

#include <stdbool.h>

typedef enum {
    SAVE_COPY_OK,
    SAVE_COPY_ERR_EXISTS,   /**< There is a save already. It is never replaced. */
    SAVE_COPY_ERR_EMPTY,    /**< The other save has nothing in it. */
    SAVE_COPY_ERR_READ,
    SAVE_COPY_ERR_WRITE,
} save_copy_err_t;

/** @brief Whether a save file is there and has contents. */
bool save_copy_is_there (const char *path);

/** @brief Copy a save to a place where none is, and read it back. The folder has to exist. The other save is only read. */
save_copy_err_t save_copy (const char *from, const char *to);

#endif
