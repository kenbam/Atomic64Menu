/**
 * @file box_scans.h
 * @brief The front and the back of boxes and the labels of cartridges as large as they were scanned, to read them
 * @ingroup menu
 *
 * tools/covers/make_large_box_pack.py makes menu/boxes-large.pack and menu/labels-large.pack on a PC. For each game they have the same as a file with a manual, where
 * the sheets are the sides of the box. So manual_file.h and manual_cache.h have the pictures after box_scans_open().
 */

#ifndef BOX_SCANS_H__
#define BOX_SCANS_H__

#include <stdbool.h>

typedef enum { BOX_SCANS_BOX, BOX_SCANS_LABEL } box_scans_kind_t;

/** The sheets of a box. A label is the only one. A box without a front has only one. */
enum { BOX_SCANS_BACK, BOX_SCANS_FRONT };

/**
 * @brief Open the pictures of a game. Close them with manual_file_close().
 *
 * @param directory The one with the pictures of the game, as sd:/menu/metadata/N/G/E/E
 * @return false if the pack doesn't have the game, or can't be read
 */
bool box_scans_open (const char *storage_prefix, box_scans_kind_t kind, const char *directory);

#endif /* BOX_SCANS_H__ */
