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

#define GENESIS_MAX_MB          4               /**< What the emulator has room for. The only place that says so. */
#define GENESIS_MAX_SIZE        (GENESIS_MAX_MB * 1048576)
#define GENESIS_SIZE_NOTE       (0x200000 - 16) /**< Where cart_load writes "GSIZ" and the size of the file, right below the game. */
#define GENESIS_MAX_SMD_SIZE    (GENESIS_MAX_SIZE + 512)
#define GENESIS_READ_SIZE       (0x200000 + 512)    /**< The emulator reads this much of a smaller game. What follows the game is filled. */
#define GENESIS_UPPER_AT        (0x200000)      /**< Sonic 3 on top of Sonic & Knuckles has a second header here. */
#define GENESIS_UPPER_BYTES     (0x200)
#define GENESIS_START_BYTES     (0x2E0)         /**< How much of the start of a file the functions here need. */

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

/**
 * @brief Whether the game has battery memory that the emulator keeps, by its header.
 *
 * It lies behind the game, or in front of the ROM at 0x200000 in games of more than 2 MB. The emulator decides the same way.
 *
 * @param start The first 4 KB of the file.
 * @param upper GENESIS_UPPER_BYTES from GENESIS_UPPER_AT if genesis_header_needs_upper(), otherwise NULL.
 */
bool genesis_header_has_save (const uint8_t *start, size_t length, long long size, const uint8_t *upper);

/** @brief Whether the answer of genesis_header_has_save() may be in the second header. */
bool genesis_header_needs_upper (const uint8_t *start, size_t length, long long size);

/** @brief genesis_header_check() for a file. One that can't be read is not a game. */
genesis_check_t genesis_header_check_file (const char *path);

#endif
