/**
 * @file box_scans.h
 * @brief The front and the back of boxes and the labels of cartridges as large as they were scanned, to read them
 * @ingroup menu
 *
 * tools/covers/make_large_box_pack.py makes menu/boxes-large.pack and menu/labels-large.pack on a PC. For each game they have the same as a file with a manual, where
 * the sheets are the sides of the box. So manual_file.h and manual_cache.h have the pictures after box_scans_poll().
 */

#ifndef BOX_SCANS_H__
#define BOX_SCANS_H__

#include <stdbool.h>

typedef enum { BOX_SCANS_BOX, BOX_SCANS_LABEL } box_scans_kind_t;

/** The sheets of a box. A label is the only one. A box without a front has only one. */
enum { BOX_SCANS_BACK, BOX_SCANS_FRONT };

typedef enum {
    BOX_SCANS_FAILED,
    BOX_SCANS_GOES_ON,  /**< Call it again in the next frame */
    BOX_SCANS_OPEN,
} box_scans_state_t;

/**
 * @brief Look for a game in the pack. The end of the pack is some frames away, so box_scans_poll() opens the pictures.
 *
 * @param directory The one with the pictures of the game, as sd:/menu/metadata/N/G/E/E
 * @return false if the pack doesn't have the game, or can't be read
 */
bool box_scans_open (const char *storage_prefix, box_scans_kind_t kind, const char *directory);

/** @brief Go on after box_scans_open(), once per frame. Close the pictures with manual_file_close(). */
box_scans_state_t box_scans_poll (void);

/** @brief Forget the game before its pictures are open. */
void box_scans_cancel (void);

#endif /* BOX_SCANS_H__ */
