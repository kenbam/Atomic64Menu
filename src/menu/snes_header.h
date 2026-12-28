/**
 * @file snes_header.h
 * @brief What an SNES game says about its cartridge
 * @ingroup menu
 */

#ifndef SNES_HEADER_H__
#define SNES_HEADER_H__

#include <stdio.h>

/**
 * @brief A chip in the cartridge that sodium64 doesn't have.
 *
 * @param size Of the file.
 * @return NULL if there is none, and also for a header without the right checksums: a game that could start is never named.
 */
const char *snes_header_get_missing_chip (FILE *f, long long size);

#endif
