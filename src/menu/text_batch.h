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
#include "text_commands.h"

/** @brief Returns false if the batch has to be drawn first. */
bool text_batch_add (const line_layout_t *line, int x, int y, int style);

/** @brief Characters in the batch. */
int text_batch_count (void);

/** @brief Draw all lines with libdragon and start again. */
void text_batch_draw (void);

#define TEXT_RUNS_MAX           (32)

/**
 * @brief Put the commands for the RDP together, in a fraction of the time that libdragon takes, and start again.
 *
 * Don't call it while a block is recorded.
 *
 * @param buffer    A text_command_t for each character, aligned to 16 bytes. It must stay as it is until the RDP is done.
 * @param runs      TEXT_RUNS_MAX of them
 * @return How many runs there are. With 0 the lines are still there, and only libdragon can draw them.
 */
int text_batch_put (void *buffer, text_run_t *runs);

#endif /* TEXT_BATCH_H__ */
