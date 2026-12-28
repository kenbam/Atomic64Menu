/**
 * @file song_file.c
 * @brief Reads of a WAV64 for libdragon, which stops the console when one comes back short
 * @ingroup menu
 *
 * libdragon opens the song in a file system of ours. Every read there is complete, with zeros for what is missing.
 * They are silence, except in a song with Huffman codes, where they are noise until the player ends the song.
 */

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <libdragon.h>
#include <system.h>

#include "song_file.h"
#include "utils/memory.h"
#include "utils/utils.h"
#include "wav64_file.h"

#define WAV64_HEADER_SIZE   (32)
#define SOUND_START_AT      (24)            // In the header, where it says where the sound starts
#define OPEN_RESERVE        (16 * 1024)     // What wav64_open() needs besides a copy of the header

static struct {
    int fd;
    int size;
    int position;
    uint8_t *header;        // All before the sound, only while it is opened
    int header_size;
    int moved;              // How much further the sound is than in the file, because the header of an old song was shorter
    bool failed;
} song = { .fd = -1 };

static void *open_song (char *name, int flags) {
    song.position = 0;
    return &song;
}

static int seek_song (void *file, int offset, int from) {
    song.position = offset + (from == SEEK_CUR ? song.position : from == SEEK_END ? song.size : 0);
    return song.position;
}

static int read_song (void *file, uint8_t *out, int length) {
    int done = 0;
    if (song.header && song.position < song.header_size) {
        done = MIN(length, song.header_size - song.position);
        memcpy(out, song.header + song.position, done);
    }
    if (done < length && !song.failed) {
        // A song with Huffman codes also asks for what comes after its end. But nothing starts there.
        int start = song.position + done - song.moved;
        int count = lseek(song.fd, start, SEEK_SET) == start ? read(song.fd, out + done, length - done) : -1;
        song.failed = count <= 0;
        done += MAX(count, 0);
    }
    memset(out + done, 0, length - done);
    // The RSP reads it, and libdragon writes there without the cache. It only does this itself for some formats.
    data_cache_hit_writeback_invalidate(out, length);
    song.position += length;
    return length;
}

static int close_song (void *file) {
    int result = close(song.fd);
    song.fd = -1;
    return result;
}

static filesystem_t songs = {
    .thread_safe = true,        // It has nothing to lock, and the card has its own lock
    .open = open_song,
    .lseek = seek_song,
    .read = read_song,
    .close = close_song,
};

static mp3player_err_t read_header (void) {
    uint8_t start[WAV64_HEADER_SIZE];
    song.size = lseek(song.fd, 0, SEEK_END);
    if (song.size < 0 || lseek(song.fd, 0, SEEK_SET) != 0 || read(song.fd, start, sizeof(start)) != sizeof(start)) {
        return MP3PLAYER_ERR_IO;
    }
    const uint8_t *at = &start[SOUND_START_AT];
    uint32_t size = ((uint32_t)at[0] << 24) | (at[1] << 16) | (at[2] << 8) | at[3];
    song.moved = 0;
    if (start[4] < WAV64_VERSION) {
        uint8_t old[WAV64_OLD_HEADER_MAX];
        song.header = malloc(WAV64_NEW_HEADER_SIZE);
        if (!song.header || !memory_is_free(WAV64_NEW_HEADER_SIZE + OPEN_RESERVE)) {
            return MP3PLAYER_ERR_OUT_OF_MEM;
        }
        if (lseek(song.fd, 0, SEEK_SET) != 0 || read(song.fd, old, sizeof(old)) != sizeof(old)) {
            return MP3PLAYER_ERR_IO;
        }
        int old_size = wav64_file_convert_header(old, song.header);
        song.header_size = WAV64_NEW_HEADER_SIZE;
        song.moved = WAV64_NEW_HEADER_SIZE - old_size;
        song.size += song.moved;
        return old_size > 0 ? MP3PLAYER_OK : MP3PLAYER_ERR_OLD_FILE;
    }
    if (size < sizeof(start) || size > (uint32_t)song.size) {
        return MP3PLAYER_ERR_INVALID_FILE;
    }
    song.header_size = size;
    song.header = malloc(size);
    if (!song.header || !memory_is_free(size + OPEN_RESERVE)) {
        return MP3PLAYER_ERR_OUT_OF_MEM;
    }
    memcpy(song.header, start, sizeof(start));
    int rest = size - sizeof(start);
    return read(song.fd, song.header + sizeof(start), rest) == rest ? MP3PLAYER_OK : MP3PLAYER_ERR_IO;
}

mp3player_err_t song_file_open (wav64_t *wav64, const char *path) {
    static bool is_attached = false;
    if (!is_attached) {
        is_attached = attach_filesystem("song:/", &songs) == 0;
    }
    song.failed = false;
    song.fd = is_attached ? open(path, O_RDONLY) : -1;
    mp3player_err_t err = song.fd < 0 ? MP3PLAYER_ERR_IO : read_header();
    if (err == MP3PLAYER_OK) {
        wav64_open(wav64, "song:/wav64");
    } else if (song.fd >= 0) {
        close_song(NULL);
    }
    free(song.header);
    song.header = NULL;
    return err;
}

bool song_file_has_failed (void) {
    return song.failed;
}
