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

/* Songs from older versions of audioconv64. These are made by hand from the history of libdragon: version 4 looks like
   a real file, but there was none of version 5 and 6. */

/** 640 samples in mono, which are 40 frames of 9 bytes. Returns where the sound starts. */
static int put_old_song (int version, bool has_tables) {
    int size = version == 4 ? 88 : 96;
    memset(file, 0, sizeof(file));
    if (has_tables) {
        put_tables();
        memmove(&file[28 + size - 76], &file[52], 72);
        memset(&file[28], 0, size - 76);
    }
    memcpy(file, "WV64\x00\x01\x01\x10", 8);
    file[4] = version;
    put_be32(8, 32000);
    put_be32(12, 640);
    put_be32(16, 0);
    put_be32(20, 28 + size + 128);
    put_be32(24, 48);
    file[28] = 4;
    file[29] = 2;
    file[version == 4 ? 30 : 31] = has_tables;
    for (int i = 0; i < 4; i++) {
        file[28 + size - 4 + i] = 0;
    }
    for (int i = 28 + size; i < (int)sizeof(file); i++) {
        file[i] = i - size;         // The codebook, and then the sound
    }
    return 28 + size + 128;
}

/** The same song as version 10 */
static void put_new_song (bool has_tables) {
    memset(file, 0, sizeof(file));
    if (has_tables) {
        put_tables();
    }
    memcpy(file, "WV64\x0A\x01\x01\x10", 8);
    put_be32(8, 32000);
    put_be32(12, 640);
    put_be32(24, 264);
    put_be32(28, 48);
    file[32] = 4;
    file[33] = 2;
    file[35] = has_tables;
    for (int i = 0; i < 128; i++) {
        file[128 + i] = 28 + i;
    }
}

static void test_old_versions (void) {
    uint8_t header[WAV64_NEW_HEADER_SIZE];
    for (int version = 4; version <= 6; version++) {
        for (int has_tables = 0; has_tables < 2; has_tables++) {
            int start = put_old_song(version, has_tables);
            CHECK(check(sizeof(file)) == MP3PLAYER_OK && !wav64_file_is_old("song.wav64"));
            CHECK(wav64_file_convert_header(file, header) == start);
            put_new_song(has_tables);
            CHECK(memcmp(header, file, sizeof(header)) == 0);
        }
        int start = put_old_song(version, false);
        CHECK(check(start + 360) == MP3PLAYER_OK);
        CHECK(check(start + 359) == MP3PLAYER_ERR_INVALID_FILE);        // Cut in the sound
        CHECK(check(start - 1) == MP3PLAYER_ERR_OLD_FILE);
        CHECK(check(start - 20) != MP3PLAYER_OK && wav64_file_is_old("song.wav64"));    // In the header
        CHECK(check(40) == MP3PLAYER_ERR_OLD_FILE && check(30) == MP3PLAYER_ERR_OLD_FILE && check(8) == MP3PLAYER_ERR_OLD_FILE);

        // A loop is not used, the player repeats all of a song
        put_be32(16, 0x7FFFFFFF);
        CHECK(check(sizeof(file)) == MP3PLAYER_OK && wav64_file_convert_header(file, header) == start && header[16] == 0 && header[19] == 0);
        // Longer than the file, and too long for the mixer
        put_be32(12, 640000);
        CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
        put_be32(12, 0xFFFFFFFF);
        CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
        put_be32(12, 0);
        CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);

        put_old_song(version, false);
        file[6] = 2;                    // In stereo the sound is in another order
        CHECK(check(sizeof(file)) == MP3PLAYER_ERR_OLD_FILE && wav64_file_is_old("song.wav64"));
        put_old_song(version, false);
        put_be32(20, start + 40);       // One place to start from
        CHECK(check(sizeof(file)) == MP3PLAYER_ERR_OLD_FILE);
        put_old_song(version, false);
        file[5] = 3;                    // Opus
        CHECK(check(sizeof(file)) == MP3PLAYER_ERR_OLD_FILE);
        put_old_song(version, false);
        file[7] = 8;
        CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
        put_old_song(version, true);
        file[28 + (version == 4 ? 88 : 96) - 76] = 0x9F;    // A table that is wrong
        CHECK(check(sizeof(file)) == MP3PLAYER_ERR_INVALID_FILE);
    }
    for (int version = 0; version < 10; version++) {
        put_old_song(version, false);
        CHECK((check(sizeof(file)) == MP3PLAYER_OK) == (version >= 4 && version <= 6));
    }
}

/** With any wrong bytes, an old song plays only if the same song as version 10 would. */
static void test_broken_old_songs (void) {
    uint8_t header[WAV64_NEW_HEADER_SIZE];
    int played = 0;
    srand(1);
    for (int i = 0; i < 30000; i++) {
        int start = put_old_song(4 + (i % 3), i & 1);
        for (int j = rand() % 3; j >= 0; j--) {
            file[5 + (rand() % (start - 128 - 5))] = rand();
        }
        bool plays = check(sizeof(file)) == MP3PLAYER_OK;
        if (wav64_file_convert_header(file, header) != start) {
            CHECK(!plays);
            continue;
        }
        memmove(&file[sizeof(header)], &file[start], sizeof(file) - sizeof(header));
        memcpy(file, header, sizeof(header));
        CHECK((check(sizeof(file) - sizeof(header) + start) == MP3PLAYER_OK) == plays);
        played += plays;
    }
    CHECK(played > 1000);
}

int main (void) {
    test_old_versions();
    test_broken_old_songs();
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
