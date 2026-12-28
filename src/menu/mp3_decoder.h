/**
 * @file mp3_decoder.h
 * @brief Decodes an MP3 in pieces of 576 samples, half of a frame
 * @ingroup menu
 */

#ifndef MP3_DECODER_H__
#define MP3_DECODER_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MINIMP3_ONLY_MP3
#include <minimp3/minimp3.h>

#define MP3_PIECE_SAMPLES   (576)
#define MP3_FRAME_BYTES_MAX (2304)

/** @brief Size of the tag with title and picture in front of the music, 0 without one. */
size_t mp3_decoder_get_tag_size (const uint8_t *data, size_t size);

/** @brief How many frames the first one says there are. 0 if it doesn't say so. */
uint32_t mp3_decoder_get_frames (const uint8_t *frame, int size);

/** @brief Forget the frame that was begun, before continuing somewhere else. */
void mp3_decoder_reset (void);

/** @brief Whether a piece of the last frame was not decoded yet. */
bool mp3_decoder_has_piece (void);

/**
 * @brief Go to the next piece, which can be in a new frame.
 *
 * @param info Its `frame_bytes` are to be skipped, also without a piece. None are left, and none were found, if it is 0.
 * @return Whether there is a piece to decode.
 */
bool mp3_decoder_next (mp3dec_t *dec, const uint8_t *data, int size, mp3dec_frame_info_t *info);

/** @brief Decode this piece to MP3_PIECE_SAMPLES samples with one or two channels, see mp3_filter_run() for `out`. */
void mp3_decoder_decode (mp3dec_t *dec, int16_t *out, int channels);

#endif
