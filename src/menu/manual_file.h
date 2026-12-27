/**
 * @file manual_file.h
 * @brief The pictures of a scanned manual
 * @ingroup menu
 *
 * tools/manuals/make_manuals.py makes the files on a PC. A manual is one file, with each sheet as it fits on the screen
 * and its one or two pages as wide as the screen. Older manuals are a folder with one large picture per sheet.
 */

#ifndef MANUAL_FILE_H__
#define MANUAL_FILE_H__

#include <stdbool.h>
#include <stdint.h>

#include "flashcart/async_file.h"

#define MANUAL_EXTENSION    ".manual"

/** Pictures of a sheet. In an older manual, all three are the same. */
typedef enum {
    MANUAL_SHEET,       /**< Fits on the screen */
    MANUAL_PAGE,        /**< The only page, or the left one */
    MANUAL_PAGE_RIGHT,
    MANUAL_PICTURES
} manual_part_t;

typedef struct {
    int width, height;          /**< 0 if there is no such page */
    int strip_lines;            /**< Lines that are stored together */
    int strip_bytes;
    int size;                   /**< Of the picture in bytes */
    uint32_t offset;            /**< Of the first strip in the file */
    bool unreadable;            /**< Of an older manual: the file could not be opened */
} manual_picture_t;

/**
 * A strip of a new manual has blocks of 64 x 64 pixels. It starts with 4 palettes of 16 colors for each block, one for each quarter.
 * The pixels of the whole strip follow, 4 bits each. The last strip is complete too. In an older manual the pixels are RGBA16.
 */
#define MANUAL_BLOCK            (64)
#define MANUAL_BLOCK_COLORS     (4 * 16)
#define MANUAL_PALETTE_BYTES(width) (((width) + MANUAL_BLOCK - 1) / MANUAL_BLOCK * MANUAL_BLOCK_COLORS * (int)sizeof(uint16_t))

/** Of one strip, what the smallest band of the cache holds. make_manuals.py makes nothing wider than a TV shows. */
#define MANUAL_WIDTH_MAX        (576)
#define MANUAL_STRIP_BYTES_MAX  (MANUAL_PALETTE_BYTES(MANUAL_WIDTH_MAX) + (MANUAL_WIDTH_MAX / 2 * MANUAL_BLOCK))

/** @brief Open a file, or the folder of an older manual. Close the last one before. Returns false if it can't be read or is damaged. */
bool manual_file_open (const char *path);

void manual_file_close (void);

/** @brief Number of sheets. */
int manual_file_count (void);

/** @brief The sheet to show first. */
int manual_file_start (void);

/** @brief Older manuals have one picture per sheet, with one or two pages in it. */
bool manual_file_is_old (void);

/** @brief Whether manual_file_get() doesn't have to read the card. */
bool manual_file_is_known (int sheet);

/** @brief Get the size of a picture. Returns NULL if it can't be read. */
const manual_picture_t *manual_file_get (int sheet, manual_part_t part);

/** @brief The file with a picture, to read it. It stays valid until this is called for another sheet. Returns NULL if it can't be opened. */
async_file_t *manual_file_use (int sheet);

/** @brief A read failed. FatFs only tries again after the file is opened again, so do that at the next use. */
void manual_file_failed (void);

/** @brief Forget the read that goes on. */
void manual_file_cancel (void);

/** @brief Try to open pictures of an older manual again that could not be opened. */
void manual_file_retry (void);

#endif /* MANUAL_FILE_H__ */
