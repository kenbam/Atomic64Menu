/**
 * @file snes_header.h
 * @brief What an SNES game says about its cartridge
 * @ingroup menu
 */

#ifndef SNES_HEADER_H__
#define SNES_HEADER_H__

#include <stdbool.h>
#include <stdio.h>

/**
 * @brief A chip in the cartridge that sodium64 doesn't have.
 *
 * @param size Of the file.
 * @param has_expansion_pak sodium64 has the Cx4 then.
 * @return NULL if there is none, and also for a header without the right checksums: never a game without such a chip.
 */
const char *snes_header_get_missing_chip (FILE *f, long long size, bool has_expansion_pak);

#endif
