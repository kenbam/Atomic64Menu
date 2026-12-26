/**
 * @file wav64_file.c
 * @brief Check of WAV64 files, because libdragon stops the console on one it cannot play
 * @ingroup menu
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "wav64_file.h"

// These must match wav64_open() and the compression levels enabled in sound.c.
#define VERSION             (10)
#define FORMAT_RAW          (0)
#define FORMAT_VADPCM       (1)
#define HEADER_SIZE         (32)
#define VADPCM_HEADER_SIZE  (8)         // The part of it that is checked
#define VADPCM_STATE_SIZE   (48)
#define VADPCM_HUFFMAN      (1 << 0)
#define VADPCM_RESIDENT     (1 << 1)    // The whole song goes into memory
#define SAMPLES_MAX         (0x1FFFFFFF)

static uint32_t read_be32 (const uint8_t *data) {
    return ((uint32_t)data[0] << 24) | (data[1] << 16) | (data[2] << 8) | data[3];
}

/** Bytes of sound the file has to hold, 0 if it can't be played. */
static uint64_t get_sound_size (const uint8_t *header) {
    int format = header[5];
    int channels = header[6];
    int bits = header[7];
    uint32_t frequency = read_be32(&header[8]);
    uint32_t samples = read_be32(&header[12]);
    uint32_t loop_samples = read_be32(&header[16]);
    uint32_t loop_end = read_be32(&header[20]);

    if (memcmp(header, "WV64", 4) != 0 || header[4] != VERSION || channels < 1 || channels > 2 ||
        frequency == 0 || frequency > MUSIC_FREQUENCY_MAX || samples == 0 || samples > SAMPLES_MAX ||
        loop_end > samples || loop_samples > (loop_end ? loop_end : samples)) {
        return 0;
    }
    if (format == FORMAT_RAW) {
        return (bits == 8 || bits == 16) ? (uint64_t)samples * channels * (bits / 8) : 0;
    }

    int flags = (header[HEADER_SIZE + 2] << 8) | header[HEADER_SIZE + 3];
    int residual_bits = header[HEADER_SIZE + 6] ? header[HEADER_SIZE + 6] : 4;
    if (format != FORMAT_VADPCM || bits != 16 || read_be32(&header[28]) != VADPCM_STATE_SIZE ||
        (flags & VADPCM_RESIDENT) || residual_bits < 2 || residual_bits > 4) {
        return 0;
    }
    if (flags & VADPCM_HUFFMAN) {
        return residual_bits == 4;      // Its size is not in the header
    }
    uint64_t frames = ((uint64_t)samples + 31) / 32 * 2;
    return frames * (1 + residual_bits * 2) * channels;
}

mp3player_err_t wav64_file_check (const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return MP3PLAYER_ERR_IO;
    }
    uint8_t header[HEADER_SIZE + VADPCM_HEADER_SIZE] = {0};
    struct stat st;
    size_t header_size = fread(header, 1, sizeof(header), f);
    bool failed = ferror(f) || fstat(fileno(f), &st) != 0;
    fclose(f);
    if (failed) {
        return MP3PLAYER_ERR_IO;
    }

    uint32_t start = read_be32(&header[24]);
    uint64_t size = header_size == sizeof(header) ? get_sound_size(header) : 0;
    if (size == 0 || start < HEADER_SIZE || start + size > (uint64_t)st.st_size) {
        return MP3PLAYER_ERR_INVALID_FILE;
    }
    return MP3PLAYER_OK;
}
