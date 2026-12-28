#include <malloc.h>
#include <sys/stat.h>

#include "host.h"
#include "libdragon.h"
#include "menu/native_image.h"

#define WIDTH   (480)
#define HEIGHT  (400)
#define SHEETS  (4)
#define FRAMES  (400)

/* Reads take some frames, and end when their file is closed, like on the console. */
static struct { async_file_t *async; uint32_t size; uint8_t *out; int frames; } current;
static bool is_card_there = true, has_expansion = true;
static int opened, started, missing_sheet;
static size_t largest_piece = 1 << 20;     // Of the free memory
static int large_left = 100;               // Pieces of more than 32 KB
static size_t bytes_left = 1 << 30;
static bool has_idle_time;                 // Between two frames
static int frame_count;

#define LOOK_H__
static int room, taken_before_room;        // Steps of look_make_room() that are left
static int taken;
static int pieces = 1000, least_pieces;    // Free memory for bands of the scan of a box
static bool has_room;
static bool look_make_room (void) {
    taken_before_room += taken;
    pieces += room > 0 ? 20 : 0;
    has_room = has_room || room > 0;
    return room > 0 && room--;
}
static bool look_has_made_room (void) { return has_room; }
static void rspq_wait (void) {}
static void *malloc_uncached_aligned (int align, size_t size) {
    if (size > largest_piece || (size > 32 * 1024 && large_left-- <= 0)) {
        return NULL;
    }
    if (bytes_left < size) {
        return NULL;
    }
    bytes_left -= size;
    taken++;
    pieces--;
    least_pieces = pieces < least_pieces ? pieces : least_pieces;
    return memalign(align, size);
}
static void free_uncached (void *data) { free(data); }
#include "menu/manual_cache.c"

bool is_memory_expanded (void) { return has_expansion; }
bool memory_is_free_in_pieces (size_t bytes, size_t piece_bytes) { return bytes <= pieces * piece_bytes; }
static size_t free_piece = 1 << 20;
bool memory_is_free (size_t bytes) { return bytes <= free_piece; }
static size_t memory = 4 << 20;
size_t memory_left (void) { return memory; }

/* A new manual. Its pages are as wide and as high as they get. */
static struct {
    uint32_t magic;
    uint16_t version, sheets;
    uint32_t table_size, checksum;
    struct { uint32_t offset; uint16_t width, height; } pictures[SHEETS * MANUAL_PICTURES];
} widest = { .magic = 0x4D414E4C, .version = 1, .sheets = SHEETS, .table_size = sizeof(widest.pictures) };
static bool is_new;

int64_t async_file_get_size (async_file_t *async) { return 1 << 20; }
bool async_file_read_now (async_file_t *async, uint32_t offset, void *out, uint32_t size) {
    if (is_new) {
        memcpy(out, (uint8_t *)&widest + offset, size);
    }
    return is_card_there;
}
void async_file_cancel (async_file_t *async) { async->size = 0; if (current.async == async) { current.async = NULL; } }
void async_file_close (async_file_t *async) { async_file_cancel(async); }

bool async_file_read (async_file_t *async, uint32_t offset, void *out, uint32_t size) {
    started++;
    async->offset = offset;
    async->size = size;
    current.async = async;
    current.out = out;
    current.size = size;
    current.frames = 3;
    memset(out, 0, size);       // The sanitizer sees whether it fits
    return true;
}

background_read_state_t async_file_poll (async_file_t *async) {
    if (async->size == 0) {
        return BACKGROUND_READ_IDLE;
    }
    if (--current.frames > 0) {
        return BACKGROUND_READ_RUNNING;
    }
    if (!is_card_there) {
        return BACKGROUND_READ_FAILED;
    }
    memset(current.out, 1, current.size);
    return BACKGROUND_READ_DONE;
}

bool async_file_open_path (async_file_t *async, const char *path) {
    int sheet = is_new ? 0 : atoi(strrchr(path, '/') + 1) - 1;
    memset(async, 0, sizeof(*async));
    opened++;
    return is_card_there && sheet != missing_sheet;
}

bool native_image_read_header (const uint8_t *bytes, int max_width, int max_height, int *width, int *height) {
    *width = WIDTH;
    *height = HEIGHT;
    return true;
}

/** Like the viewer: this sheet, and later the ones around it. */
static manual_cache_state_t frames (int sheet, int count, bool *complete) {
    manual_cache_state_t state = MANUAL_CACHE_OK;
    *complete = false;
    for (int i = 0; i < count && !*complete; i++) {
        manual_cache_begin();
        *complete = manual_cache_want(sheet, MANUAL_SHEET, 0, HEIGHT - 1, MANUAL_NEEDED);
        // The viewer asks for the size of the others in the middle of a read.
        for (int other = sheet - 1; other <= sheet + 1; other += 2) {
            if (i > 0 && other >= 0 && other < SHEETS) {
                manual_cache_want(other, MANUAL_SHEET, 0, HEIGHT - 1, MANUAL_LATER);
            }
        }
        state = manual_cache_poll();
        frame_count++;
        if (state != MANUAL_CACHE_OK) {
            break;
        }
        int before = started;
        for (int pass = 0; has_idle_time && pass < 5; pass++) {
            manual_cache_continue();
        }
        CHECK(started == before);
    }
    return state;
}

static void open_old (void) {
    char text[64];
    snprintf(text, sizeof(text), "[manual]\npage_count=%d\n", SHEETS);
    mkdir("old", 0777);
    write_file("old/manifest.ini", text);
    CHECK(manual_file_open("old"));
}

static void set_checksum (void) {
    widest.checksum = 2166136261u;
    for (uint32_t *word = (uint32_t *)widest.pictures; word < (uint32_t *)(widest.pictures + SHEETS * MANUAL_PICTURES); word++) {
        widest.checksum = (widest.checksum ^ *word) * 16777619u;
    }
}

/** Closer and closer to the scan of a box, with little memory. */
static void test_scan (void) {
    is_new = true;
    for (int i = 0; i < SHEETS * MANUAL_PICTURES; i++) {
        widest.pictures[i].width = 1024;
        widest.pictures[i].height = 1024;
    }
    set_checksum();
    CHECK(manual_file_open_inside("widest.manual", 0));
    CHECK(manual_file_is_wide());
    memory = 300 * 1024;        // Bands that nobody needs yet don't get any
    for (int start = 5; start < 40; start++) {
        manual_cache_clear();
        pieces = least_pieces = start;
        room = 2;
        large_left = 100;
        has_room = false;
        // After zooming out nothing is wanted.
        for (int i = 0; i < 5; i++) {
            manual_cache_begin();
            CHECK(manual_cache_poll() == MANUAL_CACHE_OK && !has_room);
        }
        for (int lines = 7 * BLOCK_IMAGE_SIZE; lines <= 13 * BLOCK_IMAGE_SIZE; lines += 16) {
            bool complete = false;
            for (int i = 0; i < FRAMES && !complete; i++) {
                manual_cache_begin();
                complete = manual_cache_want(0, MANUAL_PAGE, 0, lines - 1, MANUAL_NEEDED);
                CHECK(manual_cache_poll() == MANUAL_CACHE_OK);
            }
            // Five pieces stay free for the 3D view.
            CHECK(complete && least_pieces >= 5 && room >= 1);
        }
        CHECK(has_room == (start < 18));
    }
    manual_cache_clear();
    manual_file_close();
    memory = 4 << 20;
    pieces = 1000;
    is_new = false;
}

int main (void) {
    bool complete;

    // The size of the next sheet comes from its file, and that ends the read of this one. The last sheet can't be opened.
    missing_sheet = SHEETS - 1;
    open_old();
    for (int sheet = 0; sheet < SHEETS - 1; sheet++) {
        CHECK(frames(sheet, FRAMES, &complete) == MANUAL_CACHE_OK && complete);
        for (int band = 0; band * manual_cache_band_height(manual_file_get(sheet, MANUAL_SHEET)) < HEIGHT; band++) {
            uint32_t serial;
            uint8_t *data = manual_cache_get(sheet, MANUAL_SHEET, band, &serial);
            CHECK(data && data[0] == 1);
        }
    }
    int before = opened;
    CHECK(!manual_file_get(SHEETS - 1, MANUAL_SHEET) && !manual_file_get(SHEETS - 1, MANUAL_SHEET) && opened - before <= 1);
    missing_sheet = -1;
    CHECK(!manual_file_get(SHEETS - 1, MANUAL_SHEET));
    manual_cache_retry();
    CHECK(manual_file_get(SHEETS - 1, MANUAL_SHEET));
    manual_cache_clear();
    manual_file_close();

    // The card is pulled out, in the middle of a read too. The reader gets a message, and can try again.
    for (int i = 1; i < 5; i++) {
        open_old();
        frames(0, i, &complete);
        is_card_there = false;
        CHECK(frames(0, FRAMES, &complete) == MANUAL_CACHE_UNREADABLE && !complete);
        before = opened + started;
        CHECK(frames(0, FRAMES, &complete) == MANUAL_CACHE_UNREADABLE && opened + started == before);
        is_card_there = true;
        manual_cache_retry();
        CHECK(frames(0, FRAMES, &complete) == MANUAL_CACHE_OK && complete);
        manual_cache_clear();
        manual_file_close();
    }

    // The time between two frames makes it faster, but starts nothing.
    open_old();
    manual_cache_clear();
    manual_cache_continue();
    frame_count = 0;
    CHECK(frames(0, FRAMES, &complete) == MANUAL_CACHE_OK && complete);
    int slow = frame_count;
    manual_cache_clear();
    has_idle_time = true;
    frame_count = 0;
    CHECK(frames(0, FRAMES, &complete) == MANUAL_CACHE_OK && complete);
    CHECK(frame_count <= slow / 2 + 2);
    has_idle_time = false;

    // The free memory is in small pieces. The next manual gets large bands again.
    open_old();
    manual_cache_clear();
    int large = manual_cache_band_height(manual_file_get(0, MANUAL_SHEET));
    largest_piece = 20 * 1024;
    CHECK(frames(0, FRAMES, &complete) == MANUAL_CACHE_OK && complete);
    CHECK(manual_cache_band_height(manual_file_get(0, MANUAL_SHEET)) < large);
    manual_cache_clear();
    CHECK(manual_cache_band_height(manual_file_get(0, MANUAL_SHEET)) == large);

    // The larger pieces run out in the middle of a sheet. That is known before the first read, so nothing is read twice.
    largest_piece = 1 << 20;
    large_left = 3;
    before = started;
    CHECK(frames(0, 1, &complete) == MANUAL_CACHE_OK && started == before);
    CHECK(manual_cache_band_height(manual_file_get(0, MANUAL_SHEET)) < large);
    CHECK(frames(0, FRAMES, &complete) == MANUAL_CACHE_OK && complete);
    manual_cache_clear();

    large_left = 100;

    // Nothing fits, and there is a message.
    largest_piece = 1024;
    CHECK(frames(0, FRAMES, &complete) == MANUAL_CACHE_NO_MEMORY && !complete);
    manual_cache_clear();
    manual_file_close();
    largest_piece = 1 << 20;

    // The widest strip that a file may have fits in the small buffers.
    has_expansion = false;
    manual_picture_t wide = { .strip_lines = BLOCK_IMAGE_SIZE, .strip_bytes = MANUAL_STRIP_BYTES_MAX };
    CHECK(manual_cache_band_height(&wide) == BLOCK_IMAGE_SIZE);

    has_expansion = true;
    test_scan();
    has_expansion = false;
    has_room = false;

    // Without an Expansion Pak, room is made before the first band is taken. Then any part of any page fits.
    room = 2;
    taken = taken_before_room = 0;
    CHECK(manual_cache_reserve(432 + BLOCK_IMAGE_SIZE) == 8 * BLOCK_IMAGE_SIZE && taken == 8 && taken_before_room == 0 && room == 0);
    bytes_left = 0;     // Whatever happens later
    is_new = true;
    for (int i = 0; i < SHEETS * MANUAL_PICTURES; i++) {
        widest.pictures[i].width = MANUAL_WIDTH_MAX;
        widest.pictures[i].height = i % MANUAL_PICTURES == MANUAL_SHEET ? 432 : 1024;
    }
    set_checksum();
    CHECK(manual_file_open("widest.manual"));
    for (int y = 0; y <= 1024 - 432; y += 7) {
        complete = false;
        for (int i = 0; i < FRAMES && !complete; i++) {
            manual_cache_begin();
            complete = manual_cache_want(y % 3, MANUAL_PAGE, y, y + 432, MANUAL_NEEDED);
            manual_cache_want(y % 3, MANUAL_PAGE, 0, 1023, MANUAL_LATER);
            CHECK(manual_cache_poll() == MANUAL_CACHE_OK);
        }
        CHECK(complete);
    }
    // There is only room for a whole sheet.
    bytes_left = 7 * MANUAL_STRIP_BYTES_MAX;
    CHECK(manual_cache_reserve(432 + BLOCK_IMAGE_SIZE) == 7 * BLOCK_IMAGE_SIZE);

    // Loading ahead leaves a large piece for the rest of the menu. What is on the screen comes first.
    bytes_left = 1 << 30;
    free_piece = KEEP_PIECE_4MB - 1;
    int count = buffer_count;
    CHECK(add_buffer(false) == -1 && buffer_count == count);
    CHECK(add_buffer(true) == count);
    free_piece = KEEP_PIECE_4MB;
    CHECK(add_buffer(false) == count + 1);
    manual_cache_clear();
    manual_file_close();
    return 0;
}
