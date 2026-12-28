/**
 * @file pak_banks.h
 * @brief Controller Paks and their files, one bank at a time
 * @ingroup menu
 *
 * With 4 MB, there isn't always enough memory for a whole pak with more than one bank.
 */

#ifndef PAK_BANKS_H__
#define PAK_BANKS_H__

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "pak_image.h"
#include "pak_io.h"

/** @brief Hashes of a pak or a file, to compare them without having both in memory. */
typedef struct {
    int banks;
    uint64_t of_bank[PAK_MAX_BANKS];
    uint64_t of_all;
} pak_hashes_t;

/** @brief Whether both have the same banks. */
bool pak_hashes_match (const pak_hashes_t *a, const pak_hashes_t *b);

/** @brief Open a file for pak_banks_read(). */
FILE *pak_banks_open (const char *path);

/**
 * @brief Read one bank of a file.
 *
 * @param f From pak_banks_open().
 * @param bank From 0.
 * @param bank_data Memory for one bank.
 * @param expected What it has to be, or NULL.
 */
bool pak_banks_read (FILE *f, int bank, uint8_t *bank_data, const pak_hashes_t *expected);

/** @brief The same, but if that fails, open the file again and try once more. It is NULL if that fails too. */
bool pak_banks_read_again (FILE **f, const char *path, int bank, uint8_t *bank_data, const pak_hashes_t *expected);

/** @brief Read the first banks of a file once, for their hashes. */
bool pak_banks_hash (FILE *f, int banks, uint8_t *bank_data, pak_hashes_t *hashes);

/** @brief Whether a file starts with these banks. */
bool pak_banks_start (const char *path, const pak_hashes_t *hashes, uint8_t *bank_data);

/** @brief Whether a file has exactly these banks. Reads all of it. */
bool pak_banks_are_in (const char *path, const pak_hashes_t *hashes, uint8_t *bank_data);

#define PAK_ALL_BANKS   (-1)

/** @brief A pak in a controller, with memory for its header and one bank. */
typedef struct {
    int port;
    int banks;
    int counted;                /**< Banks that it has for sure, 0 if that wasn't checked */
    uint8_t *header;
    uint8_t *bank_data;
    pak_contents_t *contents;   /**< All zero if the pak is broken */
} open_pak_t;

/**
 * @brief Read the header of a pak. Call open_pak_close() also after an error.
 *
 * @param at_least For whatever writes to the pak: fail if it has fewer banks, and use at least these. PAK_ALL_BANKS for all that
 * it has. The first bank is selected. If reading can't tell whether the banks are there, they are counted, which changes the
 * first block for a moment. 0 is for a backup: a pak that names one bank is read without any write, and for the others the
 * first bank is selected. If the ID names more banks than there are, the pak has those that exist, and its contents are empty.
 */
pak_err_t open_pak_find (open_pak_t *pak, int port, int at_least);

/** @brief The same with a known number of banks. This never writes to the pak. */
pak_err_t open_pak_known (open_pak_t *pak, int port, int banks);

void open_pak_close (open_pak_t *pak);

/** @brief Whether the pak is still the one that was opened. For a pak_use_bank_t function. */
bool open_pak_is_same (const open_pak_t *pak, int bank, const uint8_t *data);

/** @brief A copy of a pak on the SD card. */
typedef struct {
    const char *path;           /**< NULL to only get the hashes */
    const uint8_t *label;       /**< First block of the copy instead of the one on the pak, or NULL */
    int banks;                  /**< Of the copy */
    pak_hashes_t of_pak;        /**< What was read from the pak */
    pak_hashes_t of_file;       /**< What is in the copy */
} pak_copy_t;

/**
 * @brief Read a pak and copy it to "<path>.tmp". That is read back, and stays there for pak_copy_keep() or pak_copy_drop().
 *
 * After an error there is no such file.
 */
pak_err_t pak_copy_make (pak_copy_t *copy, open_pak_t *pak, pak_progress_t progress, const char *message);

/** @brief Give the copy its name. If that fails, the old file stays. */
bool pak_copy_keep (const pak_copy_t *copy);

void pak_copy_drop (const pak_copy_t *copy);

#endif
