/**
 * @file pak_detect.h
 * @brief What joypad_accessory.patch adds to libdragon
 * @ingroup menu
 *
 * A formatted Controller Pak is recognized by its ID, and nothing is written to it. libdragon writes random bytes
 * into the first block of every pak and puts the old ones back, which goes wrong when the power goes off in between.
 */

#ifndef PAK_DETECT_H__
#define PAK_DETECT_H__

#include <stdbool.h>

/** @brief The first block of a pak that holds a virtual one begins with this and a zero. */
#define PAK_MARKER_TEXT     "VIRTUAL PAK"

/**
 * @brief Set whether a pak has banks to select, until another one is put in.
 *
 * Until then this comes from the number of banks in the ID, and a large pak can be formatted as a small one.
 */
void pak_detect_set_switching (int port, bool switching);

#endif
