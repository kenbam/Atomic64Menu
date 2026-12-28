/**
 * @file mp3_player.c
 * @brief Player for MP3 and WAV64 files
 * @ingroup ui_components
 */

#include <stdio.h>
#include <sys/stat.h>

#include <libdragon.h>

#include "mp3_player.h"
#include "remote.h"
#include "song_file.h"
#include "sound.h"
#include "utils/fs.h"
#include "utils/utils.h"
#include "wav64_file.h"

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#include <minimp3/minimp3_ex.h>
#include <minimp3/minimp3.h>

#define SEEK_PREDECODE_FRAMES   (5)
#define PROBE_BYTES_MAX         (256 * 1024)    // Without a frame in the first part, it is not an MP3
#define WAV64_VOLUME            (0.8f)
#define MP3_MAX_FRAME_SAMPLES   (MINIMP3_MAX_SAMPLES_PER_FRAME / 2)

static const char *wav64_extensions[] = { "wav64", NULL };

/** @brief MP3 File Information Structure. */
typedef struct {
    bool loaded; /**< Indicates if a file is loaded */
    char *path; /**< The file that is loaded */
    bool is_wav64; /**< It is a WAV64, so only wav64 is used and nothing of the MP3 */
    wav64_t wav64; /**< The WAV64 file */

    FILE *f; /**< File pointer */
    size_t file_size; /**< Size of the file */
    size_t data_start; /**< Start position of the data */
    uint8_t buffer[16 * 1024]; /**< Buffer for reading data */
    uint8_t *buffer_ptr; /**< Pointer to the current position in the buffer */
    size_t buffer_left; /**< Amount of data left in the buffer */

    mp3dec_t dec; /**< MP3 decoder */
    mp3dec_frame_info_t info; /**< MP3 frame information */
    mp3d_sample_t decode_scratch[MINIMP3_MAX_SAMPLES_PER_FRAME]; /**< Scratch buffer for one decoded frame */

    int seek_predecode_frames; /**< Number of frames to pre-decode when seeking */
    float duration; /**< Duration in seconds */
    float bitrate; /**< Bitrate of the MP3 file */

    bool loop; /**< Start again at the end of the file */
    bool paused; /**< Playback is on hold */

    waveform_t wave; /**< Waveform structure for playback */
} mp3player_t;

static mp3player_t *p = NULL;

/**
 * @brief Reset the MP3 decoder.
 */
static void mp3player_reset_decoder (mp3player_t *p) {
    mp3dec_init(&p->dec);
    p->seek_predecode_frames = 0;
    p->buffer_ptr = p->buffer;
    p->buffer_left = 0;
}

/**
 * @brief Fill the buffer with data from the MP3 file.
 */
static void mp3player_fill_buffer (mp3player_t *p) {
    if (feof(p->f) || p->buffer_left >= MAX_FREE_FORMAT_FRAME_SIZE) {
        return;
    }

    if (p->buffer_ptr != p->buffer) {
        memmove(p->buffer, p->buffer_ptr, p->buffer_left);
        p->buffer_ptr = p->buffer;
    }

    p->buffer_left += fread(p->buffer + p->buffer_left, 1, sizeof(p->buffer) - p->buffer_left, p->f);
}

/**
 * @brief Move past the frame that was just decoded.
 *
 * `frame_bytes` already includes `frame_offset`, the bytes skipped before the frame.
 */
static void mp3player_consume_frame (void) {
    size_t used = p->info.frame_bytes;
    if (used > p->buffer_left) {
        used = p->buffer_left;
    }
    p->buffer_ptr += used;
    p->buffer_left -= used;
}

/**
 * @brief Go back to the first frame of the file.
 */
static bool mp3player_rewind (void) {
    if (fseek(p->f, p->data_start, SEEK_SET)) {
        return false;
    }
    mp3player_reset_decoder(p);
    return true;
}

/**
 * @brief Read waveform data for playback.
 * 
 * @param ctx Context pointer.
 * @param sbuf Sample buffer.
 * @param wpos Write position.
 * @param wlen Write length.
 * @param seeking Indicates if seeking is in progress.
 */
static void mp3player_wave_read (void *ctx, samplebuffer_t *sbuf, int wpos, int wlen, bool seeking) {
    bool rewound = false;

    while (wlen > 0) {
        mp3player_fill_buffer(p);

        int samples = mp3dec_decode_frame(&p->dec, p->buffer_ptr, p->buffer_left, p->decode_scratch, &p->info);
        mp3player_consume_frame();

        if (samples > 0) {
            // A frame can differ from the first one, for example in a file made by joining others.
            int channels = p->wave.channels;
            short *buffer = (short *) (samplebuffer_append(sbuf, samples));

            if (p->seek_predecode_frames > 0) {
                p->seek_predecode_frames -= 1;
                memset(buffer, 0, samples * sizeof(short) * channels);
            } else if (p->info.channels == channels) {
                memcpy(buffer, p->decode_scratch, samples * sizeof(short) * channels);
            } else {
                for (int i = 0; i < samples; i++) {
                    if (channels == 2) {
                        buffer[i * 2] = buffer[i * 2 + 1] = p->decode_scratch[i];
                    } else {
                        buffer[i] = p->decode_scratch[i * 2];
                    }
                }
            }

            wlen -= samples;
            rewound = false;
            continue;
        }

        if (p->info.frame_bytes > 0) {
            continue;
        }

        if (p->loop && !rewound && !ferror(p->f) && mp3player_rewind()) {
            rewound = true;
            continue;
        }

        // Nothing left to decode. A broken tail counts as consumed so playback can finish.
        p->buffer_left = 0;
        int silence = (wlen < MP3_MAX_FRAME_SAMPLES) ? wlen : MP3_MAX_FRAME_SAMPLES;
        short *buffer = (short *) (samplebuffer_append(sbuf, silence));
        memset(buffer, 0, silence * sizeof(short) * p->wave.channels);
        wlen -= silence;
    }
}

/**
 * @brief Calculate the duration of the MP3 file.
 * 
 * @param p The player.
 * @param samples Number of samples.
 */
static void mp3player_calculate_duration (mp3player_t *p, int samples) {
    uint32_t frames;
    int delay, padding;

    long data_size = (p->file_size - p->data_start);
    if (mp3dec_check_vbrtag((const uint8_t *) (p->buffer_ptr), p->info.frame_bytes, &frames, &delay, &padding) > 0 && frames > 0) {
        p->duration = (frames * samples) / (float) (p->info.hz);
        p->bitrate = (data_size * 8) / p->duration;
    } else {
        // A free format file has no bitrate in its header.
        p->bitrate = p->info.bitrate_kbps
            ? p->info.bitrate_kbps * 1000.0f
            : (p->info.frame_bytes * 8.0f * p->info.hz) / samples;
        p->duration = p->bitrate > 0 ? data_size / (p->bitrate / 8) : 0;
    }
}

/**
 * @brief Initialize the MP3 player mixer.
 */
void mp3player_mixer_init (void) {
    mixer_ch_set_limits(SOUND_MP3_PLAYER_CHANNEL, 16, MUSIC_FREQUENCY_MAX, 0);
}

/**
 * @brief Initialize the MP3 player.
 * 
 * @return mp3player_err_t Error code.
 */
mp3player_err_t mp3player_init (void) {
    if (p != NULL) {
        mp3player_deinit();
    }

    p = calloc(1, sizeof(mp3player_t));

    if (p == NULL) {
        return MP3PLAYER_ERR_OUT_OF_MEM;
    }

    mp3player_reset_decoder(p);

    return MP3PLAYER_OK;
}

/**
 * @brief Deinitialize the MP3 player.
 */
void mp3player_deinit (void) {
    if (p == NULL) {
        return;
    }

    mp3player_unload();
    free(p);
    p = NULL;
}

static mp3player_err_t load_wav64 (const char *path) {
    mp3player_err_t err = song_file_open(&p->wav64, path);
    if (err != MP3PLAYER_OK) {
        return err;
    }
    p->duration = p->wav64.wave.len / p->wav64.wave.frequency;
    return MP3PLAYER_OK;
}

static mp3player_err_t load_mp3 (mp3player_t *p, const char *path) {
    if ((p->f = fopen(path, "rb")) == NULL) {
        return MP3PLAYER_ERR_IO;
    }
    struct stat st;
    if (fstat(fileno(p->f), &st)) {
        fclose(p->f);
        return MP3PLAYER_ERR_IO;
    }
    p->file_size = st.st_size;

    p->wave = (waveform_t) {
        .name = "mp3player",
        .bits = 16,
        .channels = 2,
        .frequency = 44100,
        .len = WAVEFORM_MAX_LEN - 1,
        .loop_len = WAVEFORM_MAX_LEN - 1,
        .read = mp3player_wave_read,
        .ctx = p,
        .append_units = MP3_MAX_FRAME_SAMPLES,
    };

    mp3player_reset_decoder(p);

    size_t probed = 0;
    while (probed < PROBE_BYTES_MAX && !(feof(p->f) && p->buffer_left == 0)) {
        mp3player_fill_buffer(p);

        if (ferror(p->f)) {
            fclose(p->f);
            return MP3PLAYER_ERR_IO;
        }

        size_t id3v2_skip = mp3dec_skip_id3v2((const uint8_t *) (p->buffer_ptr), p->buffer_left);
        if (id3v2_skip > 0) {
            if (fseek(p->f, (-p->buffer_left) + id3v2_skip, SEEK_CUR)) {
                fclose(p->f);
                return MP3PLAYER_ERR_IO;
            }
            mp3player_reset_decoder(p);
            continue;
        }

        int samples = mp3dec_decode_frame(&p->dec, p->buffer_ptr, p->buffer_left, NULL, &p->info);
        if (samples > 0) {
            p->data_start = ftell(p->f) - p->buffer_left + p->info.frame_offset;

            p->buffer_ptr += p->info.frame_offset;
            p->buffer_left -= p->info.frame_offset;
            p->info.frame_bytes -= p->info.frame_offset;

            p->wave.channels = p->info.channels;
            p->wave.frequency = p->info.hz;

            mp3player_calculate_duration(p, samples);

            return MP3PLAYER_OK;
        }

        if (p->info.frame_bytes == 0) {
            break;
        }
        probed += p->info.frame_bytes;
        mp3player_consume_frame();
    }

    if (fclose(p->f)) {
        return MP3PLAYER_ERR_IO;
    }

    return MP3PLAYER_ERR_INVALID_FILE;
}

mp3player_err_t mp3player_check (char *path) {
    if (file_has_extensions(path, wav64_extensions)) {
        return wav64_file_check(path);
    }
    mp3player_t *other = calloc(1, sizeof(*other));
    if (!other) {
        return MP3PLAYER_ERR_OUT_OF_MEM;
    }
    mp3player_err_t err = load_mp3(other, path);
    if (err == MP3PLAYER_OK) {
        fclose(other->f);
    }
    free(other);
    return err;
}

char *mp3player_error_text (mp3player_err_t err) {
    switch (err) {
        case MP3PLAYER_ERR_OUT_OF_MEM: return "There is not enough memory to play this song.\n\nTurn the N64 off and on again.";
        case MP3PLAYER_ERR_INVALID_FILE: return "This song can't be played.\n\nIt may be damaged or of a kind\nthat the menu can't play.";
        case MP3PLAYER_ERR_OLD_FILE: return "This song was made for an older menu.\n\nConvert it again on a PC,\nor choose an MP3.";
        default: return "This song can't be read.\n\nCopy it to the SD card again.";
    }
}

/**
 * @brief Load an MP3 or WAV64 file.
 * 
 * @param path Path to the file.
 * @return mp3player_err_t Error code.
 */
mp3player_err_t mp3player_load (char *path) {
    if (p == NULL) {
        return MP3PLAYER_ERR_NO_FILE;
    }

    bool is_wav64 = file_has_extensions(path, wav64_extensions);
    mp3player_err_t err = is_wav64 ? wav64_file_check(path) : MP3PLAYER_OK;
    if (err != MP3PLAYER_OK) {
        return err;
    }

    mp3player_unload();
    char *path_copy = strdup(path);
    if (!path_copy) {
        return MP3PLAYER_ERR_OUT_OF_MEM;
    }
    err = is_wav64 ? load_wav64(path) : load_mp3(p, path);
    if (err != MP3PLAYER_OK) {
        free(path_copy);
        return err;
    }
    p->path = path_copy;
    p->is_wav64 = is_wav64;
    p->loaded = true;
    sound_music_take_failure();
    // How much time a song costs depends on its format.
    remote_song(path, is_wav64 ? (int)p->wav64.wave.frequency : p->info.hz, is_wav64 ? p->wav64.wave.channels : p->info.channels);
    return MP3PLAYER_OK;
}

/**
 * @brief Unload the file.
 */
void mp3player_unload (void) {
    if (p == NULL) {
        return;
    }

    mp3player_stop();
    if (p->loaded) {
        p->loaded = false;
        if (p->is_wav64) {
            wav64_close(&p->wav64);
        } else {
            fclose(p->f);
        }
        free(p->path);
    }
}

/**
 * @brief Path of the file that is loaded, or NULL.
 */
const char *mp3player_get_path (void) {
    return ((p != NULL) && p->loaded) ? p->path : NULL;
}

/**
 * @brief Process the MP3 player.
 * 
 * @return mp3player_err_t Error code.
 */
mp3player_err_t mp3player_process (void) {
    if ((p == NULL) || !p->loaded) {
        return MP3PLAYER_OK;
    }

    if (sound_music_take_failure() || (p->is_wav64 ? song_file_has_failed() : ferror(p->f))) {
        mp3player_unload();
        return MP3PLAYER_ERR_IO;
    }

    // The mixed music still has to be heard, so do not flush it here. A looping song goes on by itself.
    if (!p->loop && mp3player_is_finished() && mixer_ch_playing(SOUND_MP3_PLAYER_CHANNEL)) {
        mixer_ch_stop(SOUND_MP3_PLAYER_CHANNEL);
    }

    return MP3PLAYER_OK;
}

/**
 * @brief Check if the MP3 player is playing.
 * 
 * @return true if playing, false otherwise.
 */
bool mp3player_is_playing (void) {
    if (p == NULL) {
        return false;
    }

    return !p->paused && mixer_ch_playing(SOUND_MP3_PLAYER_CHANNEL);
}

/**
 * @brief Check if the MP3 player has finished playing.
 * 
 * @return true if finished, false otherwise.
 */
bool mp3player_is_finished (void) {
    if ((p == NULL) || !p->loaded) {
        return false;
    }
    if (p->is_wav64) {
        return !mixer_ch_playing(SOUND_MP3_PLAYER_CHANNEL);
    }

    return feof(p->f) && (p->buffer_left == 0);
}

/**
 * @brief Play the MP3 file.
 * 
 * @return mp3player_err_t Error code.
 */
mp3player_err_t mp3player_play (void) {
    if (p == NULL) {
        return MP3PLAYER_ERR_NO_FILE;
    }

    if (!p->loaded) {
        return MP3PLAYER_ERR_NO_FILE;
    }
    if (p->paused) {
        p->paused = false;
        sound_music_hold(false);
    }
    if (!mp3player_is_playing()) {
        float volume = 1.0f;
        if (p->is_wav64) {
            wav64_set_loop(&p->wav64, p->loop);
            wav64_play(&p->wav64, SOUND_MP3_PLAYER_CHANNEL);
            volume = WAV64_VOLUME;
        } else {
            if (mp3player_is_finished() && !mp3player_rewind()) {
                return MP3PLAYER_ERR_IO;
            }
            mixer_ch_play(SOUND_MP3_PLAYER_CHANNEL, &p->wave);
        }
        mixer_ch_set_vol(SOUND_MP3_PLAYER_CHANNEL, volume, volume);
    }
    return MP3PLAYER_OK;
}

/**
 * @brief Stop the MP3 player.
 */
void mp3player_stop (void) {
    if (p == NULL) {
        return;
    }
    // Skipping to the end during a pause stops the channel, but the pause still has to end.
    if (p->paused || mixer_ch_playing(SOUND_MP3_PLAYER_CHANNEL)) {
        p->paused = false;
        mixer_ch_stop(SOUND_MP3_PLAYER_CHANNEL);
        sound_music_fade_out();
    }
}

/**
 * @brief Toggle the MP3 player between play and stop.
 * 
 * @return mp3player_err_t Error code.
 */
mp3player_err_t mp3player_toggle (void) {
    if (mp3player_is_playing()) {
        p->paused = true;
        sound_music_hold(true);
    } else {
        return mp3player_play();
    }
    return MP3PLAYER_OK;
}

/**
 * @brief Start again at the end of the file instead of stopping.
 */
void mp3player_set_loop (bool loop) {
    if (p != NULL) {
        p->loop = loop;
    }
}

/**
 * @brief Seek to a specific position in the MP3 file.
 * 
 * @param seconds Number of seconds to seek.
 * @return mp3player_err_t Error code.
 */
mp3player_err_t mp3player_seek (int seconds) {
    if (p == NULL) {
        return MP3PLAYER_ERR_NO_FILE;
    }

    // NOTE: Rough approximation using average bitrate to calculate number of bytes to be skipped.
    //       Good enough but not very accurate for variable bitrate files.

    if (!mp3player_can_seek()) {
        return MP3PLAYER_ERR_NO_FILE;
    }

    long bytes_to_move = (long) ((p->bitrate * seconds) / 8);
    if (bytes_to_move == 0) {
        return MP3PLAYER_OK;
    }

    long position = (ftell(p->f) - p->buffer_left + bytes_to_move);
    if (position < (long) (p->data_start)) {
        position = p->data_start;
    }

    if (fseek(p->f, position, SEEK_SET)) {
        return MP3PLAYER_ERR_IO;
    }

    mp3player_reset_decoder(p);
    mp3player_fill_buffer(p);
    sound_music_flush();
    sound_music_hold(p->paused);

    if (ferror(p->f)) {
        return MP3PLAYER_ERR_IO;
    }

    p->seek_predecode_frames = (position == (long)(p->data_start)) ? 0 : SEEK_PREDECODE_FRAMES;

    return MP3PLAYER_OK;
}

/**
 * @brief Get the duration of the MP3 file.
 * 
 * @return float Duration in seconds.
 */
float mp3player_get_duration (void) {
    if ((p == NULL) || !p->loaded) {
        return 0.0f;
    }

    return p->duration;
}

/**
 * @brief Check if mp3player_seek() works for this file.
 */
bool mp3player_can_seek (void) {
    // audioconv64 stores no points to continue decoding from.
    return (p != NULL) && p->loaded && !p->is_wav64;
}

/**
 * @brief Get the progress of the MP3 file playback.
 * 
 * @return float Progress as a percentage.
 */
float mp3player_get_progress (void) {
    // NOTE: Rough approximation using file pointer instead of processed samples.
    //       Good enough but not very accurate for variable bitrate files.

    if ((p == NULL) || !p->loaded) {
        return 0.0f;
    }
    if (p->is_wav64) {
        return mp3player_is_finished() ? 1.0f : mixer_ch_get_pos(SOUND_MP3_PLAYER_CHANNEL) / p->wav64.wave.len;
    }

    long data_size = p->file_size - p->data_start;
    long data_consumed = ftell(p->f) - (long)(p->buffer_left);
    long data_position = (data_consumed > (long)(p->data_start)) ? (data_consumed - (long)(p->data_start)) : 0;

    return data_position / (float) (data_size);
}
