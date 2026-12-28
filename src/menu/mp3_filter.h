/**
 * @file mp3_filter.h
 * @brief The last step of the MP3 decoder, on the RSP
 * @ingroup menu
 */

#ifndef MP3_FILTER_H__
#define MP3_FILTER_H__

#include <stdint.h>

/** @brief Call it after mixer_init(). */
void mp3_filter_init (void);

/** @brief Start with silence. */
void mp3_filter_reset (void);

/**
 * @brief Turn 32 bands into 576 samples. The RSP writes them in its high priority queue, like the mixer reads them.
 *
 * @param bands 32 times 18 values per channel, after the DCT of minimp3
 * @param out Aligned to 8 bytes. NULL only keeps the values for the next call.
 * @param out_channels One is made of two by leaving out the right one, and two of one by using it twice.
 */
void mp3_filter_run (const float *bands, int channels, int16_t *out, int out_channels);

#endif
