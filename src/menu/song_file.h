/**
 * @file song_file.h
 * @brief Reads of a WAV64 for libdragon, which stops the console when one comes back short
 * @ingroup menu
 */

#ifndef SONG_FILE_H__
#define SONG_FILE_H__

#include <libdragon.h>

#include "mp3_player.h"

/**
 * @brief Open a WAV64 that wav64_file_check() accepted. Only one at a time, until wav64_close().
 *
 * @return MP3PLAYER_OK, or why it was not opened.
 */
mp3player_err_t song_file_open (wav64_t *wav64, const char *path);

/** @brief Something of the song could not be read, or the file ends before it. The rest is only zeros then, so end the song. */
bool song_file_has_failed (void);

#endif
