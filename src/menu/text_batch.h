/**
 * @file text_batch.h
 * @brief Lines of text that are drawn together
 *
 * Characters with the same texture go together. Loading one takes as long as drawing a few characters.
 *
 * @ingroup menu
 */

#ifndef TEXT_BATCH_H__
#define TEXT_BATCH_H__

#include "line_layout.h"

/** @brief Returns false if the batch has to be drawn first. */
bool text_batch_add (const line_layout_t *line, int x, int y, int style);

/** @brief Characters in the batch. */
int text_batch_count (void);

/** @brief Draw all lines with libdragon and start again. */
void text_batch_draw (void);

#endif /* TEXT_BATCH_H__ */
