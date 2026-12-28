/**
 * @file genesis_header.h
 * @brief Whether a file is a Genesis game that the emulator can play
 * @ingroup menu
 */

#ifndef GENESIS_HEADER_H__
#define GENESIS_HEADER_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GENESIS_MAX_SIZE        (2097152)       /**< The emulator reads 2 MB. */
#define GENESIS_MAX_SMD_SIZE    (GENESIS_MAX_SIZE + 512)
#define GENESIS_START_BYTES     (0x290)         /**< How much of the start of a file genesis_header_check() needs. */

typedef enum {
    GENESIS_GAME,
    GENESIS_NOT_A_GAME,
    GENESIS_TOO_LARGE,
} genesis_check_t;

/** @brief Whether the name ends in .md, .gen, .smd or .bin. */
bool genesis_header_has_extension (const char *path);

/**
 * @brief Decide from the name, the start of the file and its size.
 *
 * A file with a name that other files have too (.md and .bin) is a game if "SEGA" is in its header or it starts like an .smd file.
 * A .gen or .smd file also counts if its first two addresses are plausible, as the emulator decides. That is how games without "SEGA" play.
 *
 * @param start The first bytes of the file, GENESIS_START_BYTES are used.
 * @param length How many there are.
 * @param size Of the whole file.
 */
genesis_check_t genesis_header_check (const char *path, const uint8_t *start, size_t length, long long size);

/** @brief The same for a file. One that can't be read is not a game. */
genesis_check_t genesis_header_check_file (const char *path);

#endif
