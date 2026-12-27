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

/** @brief Check only if a file is from an audioconv64 that is too old. This reads the first bytes. */
bool wav64_file_is_old(const char *path);

#endif
