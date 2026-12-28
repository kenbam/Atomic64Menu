/**
 * @file async_file.h
 * @brief Reads parts of an open file into RDRAM while the menu goes on
 * @ingroup flashcart
 *
 * With a flashcart that can't do this, or a file in many pieces, the read happens at once. Finding a place far into a large file
 * takes a few frames the first time.
 */

#ifndef ASYNC_FILE_H__
#define ASYNC_FILE_H__

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include <fatfs/ff.h>

#include "background_read.h"

typedef struct {
    FILE *file;             /**< NULL after async_file_open_path() if `fil` is used */
    bool has_fil;           /**< Without it, `file` is used */
    FIL fil;
    background_read_t read;
    bool is_found;          /**< `sector` is known. Looking again in each frame would take longer than the frame. */
    uint32_t sector;        /**< 0 to read at once */
    uint32_t offset;        /**< What is being read, to do it again after a launch that failed */
    uint32_t size;
    void *out;
} async_file_t;

/**
 * @brief Prepare to read from a file.
 *
 * @param async Doesn't need to be initialized.
 * @param file The open file, without a buffer. It stays open and belongs to the caller.
 * @param path Path of the same file.
 */
void async_file_open (async_file_t *async, FILE *file, const char *path);

/**
 * @brief Open a file that only this reads. Searches its folder once, which takes some ms with hundreds of files.
 *
 * @param async Doesn't need to be initialized. Close it with async_file_close().
 */
bool async_file_open_path (async_file_t *async, const char *path);

/** @brief Close a file of async_file_open_path(). */
void async_file_close (async_file_t *async);

/** @brief Size of a file of async_file_open_path(), or -1. */
int64_t async_file_get_size (async_file_t *async);

/**
 * @brief Go near a place without stopping the menu, before async_file_read_now().
 *
 * @return false if it has to go on in the next frame. If the place can't be reached, only the read fails.
 */
bool async_file_go_to (async_file_t *async, uint32_t offset);

/** @brief Read a small part at once, into memory that is not a surface. */
bool async_file_read_now (async_file_t *async, uint32_t offset, void *out, uint32_t size);

/**
 * @brief Start to read. An earlier read of the same file is forgotten.
 *
 * @param out Aligned to 16 bytes. The CPU must not use it before the read is done.
 * @param size A multiple of 16 bytes, or up to the end of a buffer.
 * @return false if it has to wait or is still looking for the place. Try again in the next frame, with the same values.
 */
bool async_file_read (async_file_t *async, uint32_t offset, void *out, uint32_t size);

/** @brief Continue the read. */
background_read_state_t async_file_poll (async_file_t *async);

/** @brief Forget the read. Call this before the file is closed or the memory freed. */
void async_file_cancel (async_file_t *async);

#endif /* ASYNC_FILE_H__ */
