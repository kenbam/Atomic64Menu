#include <fcntl.h>
#include <stdint.h>
#include <system.h>
#include <unistd.h>
#include "host.h"
#include "libdragon.h"
#include "menu/song_file.h"
#include "menu/wav64_file.h"

#define SOUND_START 128
#define SOUND_SIZE  4096

static filesystem_t *songs;
static void *opened;
static bool card_is_dead;
static int reads_left = -1;         // Until the card dies, -1 for never
static bool memory_is_full;
static int open_files;

ssize_t __real_read (int fd, void *out, size_t length);
ssize_t __wrap_read (int fd, void *out, size_t length) {
    if (reads_left >= 0 && reads_left-- == 0) {
        card_is_dead = true;
    }
    return card_is_dead ? -1 : __real_read(fd, out, length);
}

int __real_open (const char *path, int flags, ...);
int __wrap_open (const char *path, int flags, ...) {
    int fd = card_is_dead ? -1 : __real_open(path, flags);
    open_files += fd >= 0;
    return fd;
}

int __real_close (int fd);
int __wrap_close (int fd) {
    open_files--;
    return __real_close(fd);
}

bool memory_is_free (size_t bytes) {
    return !memory_is_full;
}

int attach_filesystem (const char *prefix, filesystem_t *filesystem) {
    CHECK(strcmp(prefix, "song:/") == 0 && !songs);
    songs = filesystem;
    return 0;
}

static uint8_t expected (int position) {
    return position * 7 + position / 256;
}

/** Reads like libdragon, and checks that all of it came and that the rest is silence. */
static void read_and_check (int position, int length, int there) {
    uint8_t out[1024];
    memset(out, 0xAA, sizeof(out));
    CHECK(songs->lseek(opened, position, SEEK_SET) == position);
    CHECK(songs->read(opened, out, length) == length);
    for (int i = 0; i < length; i++) {
        CHECK(out[i] == (position + i < SOUND_START && position + i >= 24 && position + i < 28 ? (position + i == 27 ? SOUND_START : 0)
            : i < there ? expected(position + i) : 0));
    }
    CHECK(out[length] == 0xAA);
}

static uint8_t old_song[1200];
static bool is_old_song;

/** An old song: libdragon sees the new header, and after it the sound that comes after the old one. */
static void read_old_song (void) {
    uint8_t header[WAV64_NEW_HEADER_SIZE], out[1024];
    int start = wav64_file_convert_header(old_song, header);
    int length = sizeof(old_song) - start;
    CHECK(start > 0 && songs->read(opened, out, 32) == 32 && memcmp(out, header, 32) == 0);
    CHECK(songs->read(opened, out, sizeof(header) - 32) == sizeof(header) - 32 && memcmp(out, &header[32], sizeof(header) - 32) == 0);
    CHECK(songs->read(opened, out, length) == length && memcmp(out, &old_song[start], length) == 0);
    CHECK(songs->lseek(opened, sizeof(header) - 4, SEEK_SET) == sizeof(header) - 4);
    CHECK(songs->read(opened, out, 8) == 8 && memcmp(out, &header[sizeof(header) - 4], 4) == 0 && memcmp(&out[4], &old_song[start], 4) == 0);
    CHECK(songs->lseek(opened, 0, SEEK_END) == (int)sizeof(header) + length && !song_file_has_failed());
}

/** The reads of the real one: the header, a look at what follows, a step back, and all of that. */
void wav64_open (wav64_t *wav64, const char *path) {
    opened = songs->open((char *)path, O_RDONLY);
    CHECK(opened);
    if (is_old_song) {
        read_old_song();
        return;
    }
    card_is_dead = card_is_dead || wav64->card_dies_in_open;
    read_and_check(0, 32, 32);
    uint8_t look[12];
    CHECK(songs->read(opened, look, sizeof(look)) == sizeof(look) && look[0] == expected(32));
    CHECK(songs->lseek(opened, -(int)sizeof(look), SEEK_CUR) == 32);
    read_and_check(32, SOUND_START - 32, SOUND_START - 32);
}

static void write_song (int size) {
    static uint8_t file[SOUND_START + SOUND_SIZE];
    for (int i = 0; i < (int)sizeof(file); i++) {
        file[i] = expected(i);
    }
    memcpy(&file[24], (uint8_t[]){ 0, 0, 0, SOUND_START }, 4);
    FILE *f = fopen("song.wav64", "wb");
    CHECK(f && fwrite(file, 1, size, f) == (size_t)size && fclose(f) == 0);
}

static void write_old_song (int version, int size) {
    int start = version == 4 ? 244 : 252;
    for (int i = 0; i < (int)sizeof(old_song); i++) {
        old_song[i] = i < 32 ? 0 : expected(i);
    }
    memcpy(old_song, "WV64", 4);
    memcpy(&old_song[4], (uint8_t[]){ version, 1, 1, 16 }, 4);
    old_song[23] = start;
    old_song[28] = 4;
    old_song[29] = 2;
    FILE *f = fopen("song.wav64", "wb");
    CHECK(f && fwrite(old_song, 1, size, f) == (size_t)size && fclose(f) == 0);
}

static mp3player_err_t open_song (wav64_t *wav64) {
    return song_file_open(wav64, "song.wav64");
}

int main (void) {
    wav64_t wav64 = { 0 };
    write_song(SOUND_START + SOUND_SIZE);
    CHECK(open_song(&wav64) == MP3PLAYER_OK);
    read_and_check(SOUND_START, 1000, 1000);
    read_and_check(SOUND_START + 2000, 9, 9);
    read_and_check(SOUND_START, 16, 16);
    CHECK(!song_file_has_failed());

    // The last block of a compressed song reaches past the end. That is no error, a read that starts there is one.
    read_and_check(SOUND_START + SOUND_SIZE - 100, 300, 100);
    CHECK(!song_file_has_failed());
    read_and_check(SOUND_START + SOUND_SIZE, 300, 0);
    CHECK(song_file_has_failed());
    CHECK(songs->close(opened) == 0 && open_files == 0);

    // The card dies while the song plays, and comes back
    CHECK(open_song(&wav64) == MP3PLAYER_OK && !song_file_has_failed());
    read_and_check(SOUND_START, 1000, 1000);
    card_is_dead = true;
    read_and_check(SOUND_START + 1000, 1000, 0);
    CHECK(song_file_has_failed());
    card_is_dead = false;
    read_and_check(SOUND_START + 2000, 1000, 0);
    CHECK(song_file_has_failed());
    CHECK(songs->close(opened) == 0 && open_files == 0);

    // It dies at any point of opening one
    for (int i = 0; i < 2; i++) {
        reads_left = i;
        CHECK(open_song(&wav64) == MP3PLAYER_ERR_IO && open_files == 0);
        card_is_dead = false;
    }
    reads_left = -1;
    card_is_dead = true;
    CHECK(open_song(&wav64) == MP3PLAYER_ERR_IO && open_files == 0);
    card_is_dead = false;
    wav64.card_dies_in_open = true;
    CHECK(open_song(&wav64) == MP3PLAYER_OK);
    read_and_check(SOUND_START, 1000, 0);
    CHECK(song_file_has_failed());
    CHECK(songs->close(opened) == 0 && open_files == 0);
    card_is_dead = false;
    wav64.card_dies_in_open = false;

    memory_is_full = true;
    CHECK(open_song(&wav64) == MP3PLAYER_ERR_OUT_OF_MEM && open_files == 0);
    memory_is_full = false;

    for (int version = 4; version <= 6; version++) {
        is_old_song = true;
        write_old_song(version, sizeof(old_song));
        CHECK(open_song(&wav64) == MP3PLAYER_OK);
        CHECK(songs->close(opened) == 0 && open_files == 0);
        for (int i = 0; i < 2; i++) {
            reads_left = i;
            CHECK(open_song(&wav64) == MP3PLAYER_ERR_IO && open_files == 0);
            card_is_dead = false;
        }
        reads_left = -1;
        memory_is_full = true;
        CHECK(open_song(&wav64) == MP3PLAYER_ERR_OUT_OF_MEM && open_files == 0);
        memory_is_full = false;
        write_old_song(version, 200);
        CHECK(open_song(&wav64) != MP3PLAYER_OK && open_files == 0);
        is_old_song = false;
    }

    // Cut off in the header
    write_song(20);
    CHECK(open_song(&wav64) == MP3PLAYER_ERR_IO && open_files == 0);
    write_song(SOUND_START - 1);
    CHECK(open_song(&wav64) == MP3PLAYER_ERR_INVALID_FILE && open_files == 0);
    return 0;
}
