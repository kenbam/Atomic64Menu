/**
 * @file box_pack.h
 * @brief The back, the top and the sides of all boxes in one file, because thousands of small files take hours to copy to a card
 * @ingroup menu
 *
 * tools/covers/make_box_pack.py makes menu/boxes.pack on a PC.
 */

#ifndef BOX_PACK_H__
#define BOX_PACK_H__

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "utils/fs.h"

/** The numbers are in the file. The first ones are for the 3D box, as large as it is on the screen. */
typedef enum {
    BOX_PACK_LARGE_FRONT,
    BOX_PACK_LARGE_BACK,
    BOX_PACK_LARGE_TOP,
    BOX_PACK_LARGE_LEFT,
    BOX_PACK_LARGE_RIGHT,
    BOX_PACK_BACK,
    BOX_PACK_TOP,
    BOX_PACK_LEFT,
    BOX_PACK_RIGHT,
    BOX_PACK_PICTURES = 16,     /**< With room for more */
} box_pack_picture_t;

/** RGBA16 pixels without padding. */
typedef struct {
    uint32_t offset;            /**< A whole number of sectors */
    uint16_t width, height;
    uint32_t checksum;
} box_pack_entry_t;

/** Over the pixels, part by part. Starts with zeros, and `sum` is the checksum. */
typedef struct {
    uint32_t words;             /**< Of all words */
    uint32_t sum;               /**< Of `words` after each word, so that their order counts */
} box_pack_checksum_t;

/**
 * @brief Find a picture of a game.
 *
 * @param directory The one with the pictures of the game, as sd:/menu/metadata/N/G/E/E
 * @param entry Only valid after FILE_FOUND
 */
file_state_t box_pack_find (const char *storage_prefix, const char *directory, box_pack_picture_t picture, box_pack_entry_t *entry);

/**
 * @brief Open the pack to read pixels, after box_pack_find().
 *
 * @return A file for the caller to close, or NULL
 */
FILE *box_pack_open (void);

/** @param size A multiple of 4 */
void box_pack_add_to_checksum (box_pack_checksum_t *checksum, const void *data, size_t size);

/** @brief The path for async_file_open(). */
const char *box_pack_get_path (void);

#endif /* BOX_PACK_H__ */
