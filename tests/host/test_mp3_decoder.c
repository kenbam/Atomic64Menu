/* Decoding a frame in pieces has to give the same samples as minimp3 does in one go, with the filter of minimp3 in place of the RSP. */

#include <assert.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mp3_decoder.c"

#define SONGS       "src/libs/minimp3/vectors"
#define FILE_BYTES   (4 * 1024 * 1024)

static float before[15 * 64];       // Of the filter
static float loudest = 0.0f;

void mp3_filter_reset (void) {
    memset(before, 0, sizeof(before));
}

void mp3_filter_run (const float *bands, int channels, int16_t *out, int out_channels) {
    float work[(15 + 18) * 64] = { 0 }, copy[2 * 576];
    memcpy(work, before, sizeof(before));
    memcpy(copy, bands, channels * 576 * sizeof(float));
    for (int i = 0; i < channels * 576; i++) {
        // to_fixed() multiplies by 32768. More than 3e38 or a NaN would stop the console.
        assert(fabsf(bands[i]) < 1e30f);
        loudest = fmaxf(loudest, fabsf(bands[i]));
    }
    for (int i = 0; i < 18; i += 2) {
        mp3d_synth(copy + i, out + 32 * channels * i, channels, work + i * 64);
    }
    for (int i = 0; i < 15 * 64; i++) {
        if (channels == 2 || i % 2 == 0) before[i] = work[18 * 64 + i];
    }
}

static uint8_t *song;
static int size;
static long pieces, frames;

static void compare (const char *name) {
    static mp3dec_t dec, expected_dec;
    static mp3d_sample_t expected[MINIMP3_MAX_SAMPLES_PER_FRAME];
    mp3dec_init(&dec);
    mp3dec_init(&expected_dec);
    mp3_decoder_reset();

    for (int pos = 0; pos < size; ) {
        mp3dec_frame_info_t info, expected_info;
        int samples = mp3dec_decode_frame(&expected_dec, song + pos, size - pos, expected, &expected_info);
        int got = 0;
        bool has_piece = mp3_decoder_next(&dec, song + pos, size - pos, &info);
        int used = info.frame_bytes;
        assert(used == expected_info.frame_bytes);
        while (has_piece) {
            int16_t out[MP3_PIECE_SAMPLES * 2] = { 0 };
            mp3_decoder_decode(&dec, out, info.channels);
            assert(got < samples);
            if (memcmp(out, expected + got * info.channels, sizeof(int16_t) * MP3_PIECE_SAMPLES * info.channels) != 0) {
                printf("%s: other samples at byte %d\n", name, pos);
                exit(1);
            }
            got += MP3_PIECE_SAMPLES;
            pieces++;
            // Only the frame before it can say what comes next.
            has_piece = mp3_decoder_has_piece() && mp3_decoder_next(&dec, NULL, 0, &info);
        }
        assert(got == samples);
        frames++;
        if (used == 0) break;
        pos += used;
    }
}

int main (void) {
    song = malloc(FILE_BYTES);
    DIR *dir = opendir(SONGS);
    assert(song && dir);
    srand(1);
    int songs = 0;
    for (struct dirent *entry; (entry = readdir(dir)); ) {
        if (!strstr(entry->d_name, ".bit")) continue;
        char path[512];
        snprintf(path, sizeof(path), SONGS "/%s", entry->d_name);
        FILE *f = fopen(path, "rb");
        assert(f);
        size = fread(song, 1, FILE_BYTES, f);
        fclose(f);
        compare(entry->d_name);
        songs++;
        // The same song with damage
        for (int round = 0; round < 3 && size > 0; round++) {
            for (int i = 0; i < 1 + size / 2000; i++) song[rand() % size] = rand();
            compare(entry->d_name);
        }
    }
    closedir(dir);
    free(song);
    assert(songs > 50 && pieces > 10000);
    printf("%d songs, %ld frames, %ld pieces, the loudest value is %g\n", songs, frames, pieces, loudest);
    return 0;
}
