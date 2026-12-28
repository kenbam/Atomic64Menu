/**
 * @file wav64_file.h
 * @brief Check of WAV64 files, because libdragon stops the console on one it cannot play
 * @ingroup menu
 */

#ifndef WAV64_FILE_H__
#define WAV64_FILE_H__

#include "mp3_player.h"

/** @brief Fastest sample rate the music channel plays. */
#define MUSIC_FREQUENCY_MAX (48000)

/**
 * @brief Check that wav64_open() and the mixer can play a file.
 *
 * @param path Path to the WAV64 file.
 * @return MP3PLAYER_OK, or why it can't be played.
 */
mp3player_err_t wav64_file_check(const char *path);

/** @brief Check only if a file can't be played because its audioconv64 is too old. This reads the first bytes. */
bool wav64_file_is_old(const char *path);

#define WAV64_VERSION           (10)
#define WAV64_OLD_HEADER_MAX    (252)
#define WAV64_NEW_HEADER_SIZE   (264)

/**
 * @brief Make the header of a mono song of version 4, 5 or 6 one of version 10. The sound after it is the same.
 *
 * It has to pass wav64_file_check() before libdragon gets to see it.
 *
 * @param old The first WAV64_OLD_HEADER_MAX bytes of the file
 * @param header Gets WAV64_NEW_HEADER_SIZE bytes
 * @return Where the sound starts in the file, 0 if it is not such a song
 */
int wav64_file_convert_header(const uint8_t *old, uint8_t *header);

#endif
