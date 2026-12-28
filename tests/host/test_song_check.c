/* The menu checks a file that somebody wants as menu music, while another song plays. That one keeps its half frame too.
   And a song starts whenever the mixer has the memory for it, or keeps enough of the last one. */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WAV64_FILE_H__
#define SONG_FILE_H__
#define REMOTE_H__
#define remote_song(...)        ((void)0)
#define MUSIC_FREQUENCY_MAX     (48000)
#define WAVEFORM_MAX_LEN        (1 << 30)

typedef struct samplebuffer_s samplebuffer_t;
typedef struct {
    const char *name;
    int format, bits, channels, len, loop_len, append_units;
    float frequency;
    bool rsp_written;
    void (*read) (void *ctx, samplebuffer_t *sbuf, int wpos, int wlen, bool seeking);
    void *ctx;
} waveform_t;
enum { WAVEFORM_FORMAT_PCM, WAVEFORM_FORMAT_VADPCM };
typedef struct { waveform_t wave; int frame_bytes; } wav64_t;
struct samplebuffer_s { int16_t samples[2 * 48000 * 4]; int used, channels; };

static void *samplebuffer_append (samplebuffer_t *sbuf, int samples) {
    void *place = sbuf->samples + sbuf->used * sbuf->channels;
    sbuf->used += samples;
    return place;
}

#include "mp3_player.h"
#include "sound.h"

static mp3player_err_t wav64_file_check (const char *path) { return MP3PLAYER_ERR_INVALID_FILE; }
static mp3player_err_t song_file_open (wav64_t *wav64, const char *path) { return MP3PLAYER_ERR_INVALID_FILE; }
static bool song_file_has_failed (void) { return false; }
static void wav64_close (wav64_t *wav64) {}
static void wav64_set_loop (wav64_t *wav64, bool loop) {}
static void mixer_ch_set_limits (int channel, int bits, float frequency, int size) {}
static int wav64_get_bitrate (wav64_t *wav64) { return wav64->wave.frequency * wav64->wave.channels * wav64->frame_bytes * 8 / 16; }

static bool no_memory;
static int started;
static size_t asked;
bool memory_is_free (size_t bytes) {
    asked = bytes;
    return !no_memory;
}

/** The buffers of libdragon's mixer: when it keeps them, and how much a new one takes. */
static struct { int bytes, second, state; bool is_pair, for_stereo; } mixer;

/** Returns false where the real one stops the console: when the memory that it just freed is not enough and there is no other. */
static bool mixer_can_play (const waveform_t *wave, int frame_bytes) {
    bool pair = frame_bytes && wave->channels == 2;
    int samples = frame_bytes ? 83 : 1324;
    int unit = frame_bytes ? frame_bytes : 2 * wave->channels;
    int append = wave->append_units > 128 ? wave->append_units : 0;
    int bytes = ((samples + 256 + append + (append ? append : 128)) * unit + 15) / 16 * 16;
    int state = frame_bytes ? 48 : 0, freed = 0;
    if (pair != mixer.is_pair) {
        freed = pair ? mixer.bytes + mixer.state : 0;
        mixer.bytes = pair ? 0 : mixer.bytes;
        mixer.second = 0;
    }
    if (!pair && wave->channels == 2 && !mixer.for_stereo) {
        freed = mixer.bytes + mixer.state;
        mixer.bytes = 0;
    }
    if (mixer.bytes < bytes || mixer.state < state) {
        freed = mixer.bytes ? mixer.bytes + mixer.state : freed;
        // malloc() proves a chunk of 11 bytes more, in steps of 8. memalign() needs 48 more for each buffer.
        assert((bytes + state) * (pair ? 2 : 1) <= freed || (asked + 11) / 8 * 8 >= (size_t)(bytes + state + 48) + (pair ? bytes + 16 : 0));
        if (no_memory && (bytes + state) * (pair ? 2 : 1) > freed) {
            return false;
        }
        mixer.bytes = bytes;
        mixer.state = state;
        mixer.second = pair ? bytes : 0;
    }
    mixer.for_stereo |= wave->channels == 2;
    mixer.is_pair = pair;
    started++;
    return true;
}
static void mixer_ch_play (int channel, waveform_t *wave) { assert(mixer_can_play(wave, 0)); }
static void wav64_play (wav64_t *wav64, int channel) {
    assert(mixer_can_play(&wav64->wave, wav64->wave.format == WAVEFORM_FORMAT_VADPCM ? wav64->frame_bytes : 0));
}
static void mixer_ch_stop (int channel) {}
static void mixer_ch_set_vol (int channel, float left, float right) {}
static bool mixer_ch_playing (int channel) { return false; }
static float mixer_ch_get_pos (int channel) { return 0; }
void sound_music_flush (void) {}
void sound_music_hold (bool hold) {}
void sound_music_fade_out (void) {}
bool sound_music_take_failure (void) { return false; }
bool file_has_extensions (char *path, const char *extensions[]) { return false; }

/** The RSP can't run here, and this is enough to hear a difference. */
void mp3_filter_init (void) {}
void mp3_filter_reset (void) {}
void mp3_filter_run (const float *bands, int channels, int16_t *out, int out_channels) {
    for (int i = 0; out && i < 576 * out_channels; i++) {
        out[i] = bands[i % (576 * channels)] * 1000;
    }
}

#include "mp3_decoder.c"
#include "mp3_player.c"

#define SONG        "src/libs/minimp3/vectors/l3-he_mode.bit"
#define NO_SONG     "/tmp/test_song_check.mp3"
#define READS       (40)

static samplebuffer_t alone, checked;

/** Reads the song in pieces of different length. */
static void play (samplebuffer_t *out, bool check) {
    assert(mp3player_init() == MP3PLAYER_OK && mp3player_load(SONG) == MP3PLAYER_OK);
    out->channels = p->wave.channels;
    for (int i = 0; i < READS; i++) {
        p->wave.read(p, out, out->used, 200 + i * 40, false);
        if (check) {
            static mp3player_t before;
            before = *p;
            assert(mp3player_check(NO_SONG) == MP3PLAYER_ERR_INVALID_FILE);
            assert(mp3player_check(SONG) == MP3PLAYER_OK);
            assert(memcmp(&before, p, sizeof(before)) == 0);
        }
    }
    mp3player_deinit();
}

/** Any order of songs, with and without memory. */
static void test_memory (void) {
    assert(mp3player_init() == MP3PLAYER_OK && mp3player_load(SONG) == MP3PLAYER_OK);
    no_memory = true;
    assert(mp3player_play() == MP3PLAYER_ERR_OUT_OF_MEM && started == 0);
    no_memory = false;
    assert(mp3player_play() == MP3PLAYER_OK && started == 1);
    no_memory = true;
    assert(mp3player_load(SONG) == MP3PLAYER_OK && mp3player_play() == MP3PLAYER_OK && started == 2);

    int refused = 0;
    srand(1);
    for (int i = 0; i < 100000; i++) {
        if (i % 20 == 0) {
            mp3player_mixer_init();
            memset(&mixer, 0, sizeof(mixer));
        }
        no_memory = rand() % 3 > 0;
        int channels = 1 + rand() % 2, frame_bytes = 5 + 2 * (rand() % 3);
        p->is_wav64 = rand() % 2;
        p->wave.channels = channels;
        p->wav64.wave = (waveform_t) { .format = rand() % 4 > 0, .channels = channels, .frequency = rand() % 2 ? 32000 : 44100 };
        p->wav64.frame_bytes = frame_bytes;
        int before = started;
        asked = 0;
        if (mp3player_play() == MP3PLAYER_OK) {
            assert(started == before + 1);
            continue;
        }
        // Not without a reason
        assert(no_memory && started == before);
        assert(!mixer_can_play(p->is_wav64 ? &p->wav64.wave : &p->wave, p->is_wav64 && p->wav64.wave.format ? frame_bytes : 0));
        memset(&kept, 0, sizeof(kept));
        memset(&mixer, 0, sizeof(mixer));
        refused++;
    }
    assert(refused > 1000);
    p->is_wav64 = false;
    mp3player_deinit();
}

int main (void) {
    // More than the buffer, without a frame in it
    FILE *f = fopen(NO_SONG, "wb");
    assert(f);
    for (int i = 0; i < 40000; i++) fputc('a' + (i % 26), f);
    fclose(f);

    assert(mp3player_check(NO_SONG) == MP3PLAYER_ERR_INVALID_FILE);      // Without a player
    play(&alone, false);
    play(&checked, true);
    assert(alone.used > READS * 200 && alone.used == checked.used);
    assert(memcmp(alone.samples, checked.samples, sizeof(alone.samples)) == 0);
    remove(NO_SONG);

    test_memory();
    printf("%d samples\n", alone.used);
    return 0;
}
