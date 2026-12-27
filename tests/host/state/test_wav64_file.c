#include <stdint.h>
#include "host.h"
#include "menu/wav64_file.h"

#define SOUND_START (32 + 96 + (2 * 136) + 40)

static uint8_t file[SOUND_START + 4096];

static void put_be32 (int offset, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        file[offset + i] = value >> (24 - (i * 8));
    }
}

/** 640 samples in stereo, which are 40 frames of 9 bytes for each side. */
static void reset (void) {
    memset(file, 0, sizeof(file));
    memcpy(file, "WV64\x0A\x01\x02\x10", 8);
    put_be32(8, 44100);
    put_be32(12, 640);
    put_be32(24, SOUND_START);
    put_be32(28, 48);
    file[38] = 4;
}

static void put_table (int offset, const char *lengths, const char *codes) {
    for (int i = 0; i < 16; i++) {
        int length = lengths[i] == '-' ? 15 : lengths[i] - '0';
        file[offset + (i / 2)] |= length << (i % 2 ? 0 : 4);
        file[offset + 8 + i] = codes[i] - '0';
    }
}

/** Two symbols with one bit, or three with one and two */
static void put_tables (void) {
    file[32 + 3] = 1;
    put_table(52, "11--------------", "0100000000000000");
    put_table(76, "1-22------------", "0023000000000000");
    put_table(100, "44444444444444--", "0000000000000000");
    for (int i = 0; i < 16; i++) {
        file[108 + i] = i;
    }
    memset(&file[100], 0x44, 8);
}

static mp3player_err_t check (size_t size) {
    FILE *f = fopen("song.wav64", "wb");
    CHECK(f && fwrite(file, 1, size, f) == size && fclose(f) == 0);
    return wav64_file_check("song.wav64");
}

/** The codes 1, 01, 001 and so on, and one with only zeros that has this many bits */
static void put_zeros (int offset, int bits) {
    memset(&file[offset], 0xFF, 8);
    memset(&file[offset + 8], 0, 16);
    for (int i = 0; i <= bits; i++) {
        int length = i < bits ? i + 1 : bits;
        file[offset + (i / 2)] &= i % 2 ? 0xF0 | length : (length << 4) | 0x0F;
        file[offset + 8 + i] = i < bits;
    }
}

static mp3player_err_t check_zeros (int first, int second, int others) {
    reset();
    file[32 + 3] = 1;
    put_zeros(52, first);
    put_zeros(76, second);
    put_zeros(100, others);
    return check(sizeof(file));
}

static bool is_refused_with (int offset, uint8_t value) {
    reset();
    file[offset] = value;
    return check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE;
}

static mp3player_err_t check_rate (uint32_t rate) {
    reset();
    put_be32(8, rate);
    return check(sizeof(file));
}

int main (void) {
    reset();
    CHECK(check(sizeof(file)) == MP3PLAYER_OK);

    // A copy that was cut short
    CHECK(check(SOUND_START + 720) == MP3PLAYER_OK);
    CHECK(check(SOUND_START + 719) == MP3PLAYER_ERR_INVALID_FILE);
    CHECK(check(20) == MP3PLAYER_ERR_INVALID_FILE);
    CHECK(check(0) == MP3PLAYER_ERR_INVALID_FILE);

    CHECK(check_rate(48000) == MP3PLAYER_OK);
    CHECK(check_rate(8000) == MP3PLAYER_OK);
    CHECK(check_rate(48001) == MP3PLAYER_ERR_INVALID_FILE);
    CHECK(check_rate(96000) == MP3PLAYER_ERR_INVALID_FILE);
    CHECK(check_rate(0) == MP3PLAYER_ERR_INVALID_FILE);
    CHECK(check_rate(0xFFFFFFFF) == MP3PLAYER_ERR_INVALID_FILE);

    CHECK(is_refused_with(0, 'R'));
    CHECK(is_refused_with(4, 11));      // Version
    reset();
    file[4] = 4;
    CHECK(check(sizeof(file)) == MP3PLAYER_ERR_OLD_FILE);
    CHECK(wav64_file_is_old("song.wav64"));
    file[4] = 10;
    CHECK(check(sizeof(file)) == MP3PLAYER_OK);
    CHECK(!wav64_file_is_old("song.wav64"));
    CHECK(check(5) == MP3PLAYER_ERR_INVALID_FILE);
    CHECK(!wav64_file_is_old("song.wav64"));
    CHECK(!wav64_file_is_old("missing.wav64"));
    CHECK(is_refused_with(5, 3));       // Opus
    CHECK(is_refused_with(6, 0));       // Channels
    CHECK(is_refused_with(6, 3));
    CHECK(is_refused_with(7, 8));       // Bits
    CHECK(is_refused_with(12, 0x7F));   // Samples
    CHECK(is_refused_with(18, 3));      // A loop longer than the song
    CHECK(is_refused_with(22, 3));      // A loop that ends after it
    CHECK(is_refused_with(27, 31));     // Sound inside of the header
    CHECK(is_refused_with(31, 16));     // Decoder state
    CHECK(is_refused_with(35, 2));      // Kept in memory
    CHECK(is_refused_with(38, 5));      // Bits of a compressed sample

    // The part before the sound is too short for what has to be in it
    reset();
    put_be32(24, 32 + 96 + (2 * 136) - 1);
    CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
    put_be32(24, 32 + 96 + (2 * 136));
    CHECK(check(sizeof(file)) == MP3PLAYER_OK);

    // One place to start from, 8 bytes and 2 x 16
    reset();
    file[37] = 1;
    put_be32(44, 2 * 136);
    put_be32(48, (2 * 136) + 8);
    CHECK(check(sizeof(file)) == MP3PLAYER_OK);
    file[37] = 2;
    CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
    file[37] = 1;
    put_be32(44, 0x7FFFFFFC);
    CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
    put_be32(44, 2 * 136);
    put_be32(48, (2 * 136) + 16);
    CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
    CHECK(is_refused_with(32 + 8, 1));  // An address

    // The tables have to give every byte one meaning
    reset();
    put_tables();
    CHECK(check(sizeof(file)) == MP3PLAYER_OK);
    file[61] = 0;       // The second symbol has the code of the first
    CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
    reset();
    put_tables();
    file[76] = 0x2F;    // Two bits, so that nothing starts with 01
    CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
    file[76] = 0x9F;
    CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);

    // After an error only zeros are read, and libdragon only makes room for so many bits.
    CHECK(check_zeros(1, 1, 1) == MP3PLAYER_OK);
    CHECK(check_zeros(8, 8, 7) == MP3PLAYER_OK);
    CHECK(check_zeros(8, 2, 8) == MP3PLAYER_OK);
    CHECK(check_zeros(8, 3, 8) == MP3PLAYER_ERR_INVALID_FILE);
    CHECK(check_zeros(3, 8, 8) == MP3PLAYER_ERR_INVALID_FILE);
    CHECK(check_zeros(8, 8, 8) == MP3PLAYER_ERR_INVALID_FILE);

    // Not compressed: 640 samples of 2 bytes in stereo
    reset();
    file[5] = 0;
    CHECK(check(SOUND_START + 2560) == MP3PLAYER_OK);
    CHECK(check(SOUND_START + 2559) == MP3PLAYER_ERR_INVALID_FILE);
    file[7] = 8;
    CHECK(check(SOUND_START + 1280) == MP3PLAYER_OK);
    file[7] = 24;
    CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);

    CHECK(wav64_file_check("missing.wav64") == MP3PLAYER_ERR_IO);
    return 0;
}
