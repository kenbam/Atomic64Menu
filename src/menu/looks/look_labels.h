/**
 * @file look_labels.h
 * @brief Labels of cartridges in a grid, kept as pictures. Drawing their text again takes longer than everything behind it.
 * @ingroup menu
 */

#ifndef LOOK_LABELS_H__
#define LOOK_LABELS_H__

#include "../canvas.h"

/** @brief Draw a label that is there already. Returns false if it isn't. */
bool look_label_show (uint32_t key, area_t area);

/** @brief Start its picture. What is drawn until look_label_end() goes there, from 0,0 on. Returns false if there is no room, or if it can wait for the next frame. */
bool look_label_begin (uint32_t key, int width, int height);
void look_label_end (void);

/** @brief Once per frame. Without a grid, the pictures are freed soon, because covers and manuals need the memory. */
void look_labels_poll (bool is_grid);

/** @brief Free all. The RSP has to be done with them. */
void look_labels_free (void);

#endif /* LOOK_LABELS_H__ */
