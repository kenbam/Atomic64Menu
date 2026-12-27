/**
 * @file wav64_file.c
 * @brief Check of WAV64 files, because libdragon stops the console on one it cannot play
 * @ingroup menu
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "wav64_file.h"

// These must match wav64_open() and the compression levels enabled in sound.c.
#define VERSION             (10)
#define FORMAT_RAW          (0)
#define FORMAT_VADPCM       (1)
#define HEADER_SIZE         (32)
#define START_MAX           (256 * 1024)    // The part before the sound stays in memory
#define VADPCM_HEADER_SIZE  (96)
#define VADPCM_CODEBOOK     (136)       // For each channel
#define VADPCM_TABLES       (3)         // To unpack the sound, 8 bytes with lengths and 16 with codes
#define VADPCM_TABLES_START (20)
#define VADPCM_TABLE_SIZE   (24)
#define VADPCM_ZERO_BITS    (139)       // libdragon reads twice the unpacked size, and stops the console if this is not enough
#define VADPCM_POINT_SIZE   (8)         // Places where the sound can start
#define VADPCM_VECTOR_SIZE  (16)
#define VADPCM_STATE_SIZE   (48)
#define VADPCM_HUFFMAN      (1 << 0)
#define VADPCM_RESIDENT     (1 << 1)    // The whole song goes into memory
#define SAMPLES_MAX         (0x1FFFFFFF)

static uint32_t read_be32 (const uint8_t *data) {
    return ((uint32_t)data[0] << 24) | (data[1] << 16) | (data[2] << 8) | data[3];
}

/** Returns how many bits the code has that is only zeros, or -1 if the table is wrong. */
static int check_table (const uint8_t *table) {
    uint8_t symbols[256] = {0};
    for (int symbol = 0; symbol < 16; symbol++) {
        int length = (table[symbol / 2] >> (symbol % 2 ? 0 : 4)) & 15;
        int code = table[8 + symbol];
        if (length == 15) {
            continue;       // Not used
        }
        if (length > 8 || (code >> length) != 0) {
            return -1;
        }
        int count = 1 << (8 - length);
        for (int i = code * count; i < (code + 1) * count; i++) {
            if (symbols[i] != 0) {
                return -1;
            }
            symbols[i] = (symbol << 4) | length;
        }
    }
    return memchr(symbols, 0, sizeof(symbols)) ? -1 : symbols[0] & 15;
}

/** What comes between the header and the sound. */
static bool vadpcm_is_valid (const uint8_t *data, uint32_t size, int channels) {
    if (size < (uint32_t)(VADPCM_HEADER_SIZE + (channels * VADPCM_CODEBOOK)) || read_be32(&data[8]) != 0) {
        return false;
    }
    uint32_t room = size - VADPCM_HEADER_SIZE;
    uint32_t count = (data[4] << 8) | data[5], points = read_be32(&data[12]), states = read_be32(&data[16]);
    if (count > 0 && (count > INT16_MAX || points % 4 != 0 || points > room || count > (room - points) / VADPCM_POINT_SIZE ||
        states % 8 != 0 || states > room || count > (room - states) / (VADPCM_VECTOR_SIZE * channels))) {
        return false;
    }
    bool is_packed = data[3] & VADPCM_HUFFMAN;
    int bits = 0;           // Of 9 bytes when only zeros are read, as after an error
    for (int i = 0; is_packed && i < VADPCM_TABLES; i++) {
        int length = check_table(&data[VADPCM_TABLES_START + (i * VADPCM_TABLE_SIZE)]);
        if (length < 0) {
            return false;
        }
        bits += i == VADPCM_TABLES - 1 ? length * 16 : length;
    }
    return bits < VADPCM_ZERO_BITS;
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

static bool is_old (const uint8_t *header) {
    return memcmp(header, "WV64", 4) == 0 && header[4] < VERSION;
}

bool wav64_file_is_old (const char *path) {
    uint8_t start[8];
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    setbuf(f, NULL);
    bool result = fread(start, sizeof(start), 1, f) == 1 && is_old(start);
    fclose(f);
    return result;
}

mp3player_err_t wav64_file_check (const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return MP3PLAYER_ERR_IO;
    }
    uint8_t header[HEADER_SIZE + 8] = {0};
    struct stat st;
    size_t header_size = fread(header, 1, sizeof(header), f);
    if (ferror(f) || fstat(fileno(f), &st) != 0) {
        fclose(f);
        return MP3PLAYER_ERR_IO;
    }

    uint32_t start = read_be32(&header[24]);
    uint64_t size = header_size == sizeof(header) ? get_sound_size(header) : 0;
    if (size == 0 || start < HEADER_SIZE || start > START_MAX || start + size > (uint64_t)st.st_size) {
        fclose(f);
        return is_old(header) ? MP3PLAYER_ERR_OLD_FILE : MP3PLAYER_ERR_INVALID_FILE;
    }

    uint8_t *data = malloc(start);      // wav64_open() needs as much, and stops the menu without it
    mp3player_err_t err = data ? MP3PLAYER_OK : MP3PLAYER_ERR_OUT_OF_MEM;
    if (data && (fseek(f, 0, SEEK_SET) != 0 || fread(data, 1, start, f) != start)) {
        err = MP3PLAYER_ERR_IO;
    } else if (data && header[5] == FORMAT_VADPCM && !vadpcm_is_valid(&data[HEADER_SIZE], start - HEADER_SIZE, header[6])) {
        err = MP3PLAYER_ERR_INVALID_FILE;
    }
    free(data);
    fclose(f);
    return err;
}
