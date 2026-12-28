/**
 * @file manual_cache.c
 * @brief Keeps the parts of a manual in memory that are on the screen or come next
 * @ingroup menu
 */

#include <libdragon.h>

#include "look.h"
#include "manual_cache.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define BAND_BYTES          (64 * 1024)                         // The music waits for a read, so a larger one drops frames
#define BAND_BYTES_SMALLER  (32 * 1024)
#define BAND_BYTES_4MB      (MANUAL_STRIP_BYTES_MAX)
#define BAND_BYTES_OLD      (16 * 1024)                         // The same for an older manual, one strip of a wide page
#define BAND_BYTES_WIDE     (MANUAL_STRIP_BYTES_WIDE)           // The scan of a box needs the Expansion Pak, but gets what is left of it
#define WIDE_PIECE          (BAND_BYTES_WIDE + 128)             // With what malloc adds
#define SCENE_PIECES        (5)                                 // One of them for a scan that moves
#define BUFFERS_MAX         (MANUAL_BANDS_MAX)
#define WANTS_MAX           (128)
#define TRIES_MAX           (3)
#define KEEP_FREE           (512 * 1024)
#define KEEP_FREE_4MB       (128 * 1024)
#define KEEP_PIECE_4MB      (64 * 1024)     // In one piece. Only what is on the screen takes more
#define KEEP_FREE_NEEDED    (48 * 1024)
#define FRAMES_IN_USE       (3)

typedef struct {
    int sheet, band;
    manual_part_t part;
} band_t;

typedef struct {
    uint8_t *data;
    band_t key;
    bool ready;
    uint32_t serial;
    uint32_t drawn;     // The last frame with it
} buffer_t;

static buffer_t buffers[BUFFERS_MAX];
static int buffer_count;
static int smaller;             // How often there was no memory for larger bands
static int reading = -1;        // The buffer that is being filled

static struct {
    band_t key;
    manual_want_t want;
} wants[WANTS_MAX];
static int want_count;

static uint32_t frame = FRAMES_IN_USE;
static uint32_t serials;
static band_t failed;
static int failures;

static int band_bytes (void) {
    if (manual_file_is_wide()) {
        return BAND_BYTES_WIDE;
    }
    if (!is_memory_expanded()) {
        return BAND_BYTES_4MB;
    }
    return smaller == 0 ? BAND_BYTES : smaller == 1 ? BAND_BYTES_SMALLER : manual_file_is_old() ? BAND_BYTES_OLD : BAND_BYTES_4MB;
}

static bool is_same (const band_t *a, const band_t *b) {
    return a->sheet == b->sheet && a->part == b->part && a->band == b->band;
}

/** An older manual has only one picture per sheet. */
static band_t make_key (int sheet, manual_part_t part, int band) {
    return (band_t) { .sheet = sheet, .part = manual_file_is_old() ? MANUAL_SHEET : part, .band = band };
}

static int find_buffer (const band_t *key) {
    for (int i = 0; i < buffer_count; i++) {
        if (is_same(&buffers[i].key, key)) {
            return i;
        }
    }
    return -1;
}

static int find_want (const band_t *key) {
    for (int i = 0; i < want_count; i++) {
        if (is_same(&wants[i].key, key)) {
            return i;
        }
    }
    return want_count;
}

static void cancel_reading (void) {
    if (reading >= 0) {
        manual_file_cancel();
        buffers[reading].key.sheet = -1;
        reading = -1;
    }
}

static void free_buffers (void) {
    cancel_reading();
    rspq_wait();    // The last frame may still be drawing them
    for (int i = 0; i < buffer_count; i++) {
        free_uncached(buffers[i].data);
    }
    buffer_count = 0;
    want_count = 0;
    failures = 0;
}

void manual_cache_clear (void) {
    free_buffers();
    smaller = 0;
}

/** After a while the free memory is in many pieces. Smaller bands fit in more of them. */
static bool use_smaller_bands (void) {
    if (!is_memory_expanded() || manual_file_is_wide() || smaller == 2) {
        return false;
    }
    free_buffers();
    smaller++;
    return true;
}

int manual_cache_band_height (const manual_picture_t *picture) {
    return MAX(1, band_bytes() / picture->strip_bytes) * picture->strip_lines;
}

static void fail (void) {
    band_t key = buffers[reading].key;
    failures = failures > 0 && is_same(&failed, &key) ? failures + 1 : 1;
    failed = key;
    cancel_reading();
    manual_file_failed();
}

/** See whether the last read is done. */
static void finish_reading (void) {
    if (reading >= 0 && find_want(&buffers[reading].key) == want_count) {
        cancel_reading();
    }
    if (reading >= 0) {
        async_file_t *file = manual_file_use(buffers[reading].key.sheet);
        background_read_state_t state = file ? async_file_poll(file) : BACKGROUND_READ_FAILED;
        if (state == BACKGROUND_READ_RUNNING) {
            return;
        }
        if (state == BACKGROUND_READ_IDLE) {
            cancel_reading();       // The file of another sheet was opened, and that ended the read
        } else if (state == BACKGROUND_READ_DONE) {
            buffers[reading].ready = true;
            buffers[reading].serial = ++serials;
            reading = -1;
        } else {
            fail();
        }
    }
}

void manual_cache_begin (void) {
    finish_reading();
    frame++;
    want_count = 0;
}

bool manual_cache_want (int sheet, manual_part_t part, int first_line, int last_line, manual_want_t want) {
    const manual_picture_t *picture = manual_file_get(sheet, part);
    if (!picture || picture->width == 0) {
        return false;
    }
    int height = manual_cache_band_height(picture);
    bool complete = true;
    for (int band = MAX(first_line, 0) / height; band <= MIN(last_line, picture->height - 1) / height; band++) {
        band_t key = make_key(sheet, part, band);
        int buffer = find_buffer(&key);
        complete = complete && buffer >= 0 && buffers[buffer].ready;
        if (want_count < WANTS_MAX && find_want(&key) == want_count) {
            wants[want_count].key = key;
            wants[want_count++].want = want;
        }
    }
    return complete;
}

static int add_buffer (bool needed) {
    if (buffer_count == BUFFERS_MAX || memory_left() < (size_t)(band_bytes() + (needed ? KEEP_FREE_NEEDED : is_memory_expanded() ? KEEP_FREE : KEEP_FREE_4MB))) {
        return -1;
    }
    uint8_t *data = malloc_uncached_aligned(16, band_bytes());
    if (!data) {
        return -1;
    }
    if (!needed && !is_memory_expanded() && !memory_is_free(KEEP_PIECE_4MB)) {
        free_uncached(data);
        return -1;
    }
    buffers[buffer_count] = (buffer_t) { .data = data, .key.sheet = -1 };
    return buffer_count++;
}

/** The buffer with what is needed the least, and less than this. */
static int find_least_wanted (int want) {
    int found = -1, last = want;
    for (int i = 0; i < buffer_count; i++) {
        int order = find_want(&buffers[i].key);
        if (order > last) {
            last = order;
            found = i;
        }
    }
    // What is not wanted at all can always go, the rest only for something on the screen.
    return last == want_count || wants[want].want == MANUAL_NEEDED ? found : -1;
}

/** The 3D view around a scan needs memory in every frame, in pieces of about this size. Without it the frames take twice as long. */
static void leave_memory_for_scene (int bands) {
    if (manual_file_is_wide() && !look_has_made_room() && !memory_is_free_in_pieces((bands + SCENE_PIECES) * WIDE_PIECE, WIDE_PIECE)) {
        look_make_room();
    }
}

static int get_buffer (int want) {
    bool needed = wants[want].want == MANUAL_NEEDED;
    int buffer = 0;
    while (buffer < buffer_count && buffers[buffer].key.sheet >= 0) {
        buffer++;
    }
    if (buffer == buffer_count) {
        buffer = add_buffer(false);
    }
    if (buffer < 0) {
        buffer = find_least_wanted(want);
    }
    if (buffer < 0 && needed) {
        leave_memory_for_scene(1);      // Closer, the larger scan needs more bands than at the start
        do {
            buffer = add_buffer(true);
        } while (buffer < 0 && look_make_room());
    }
    if (buffer >= 0 && frame - buffers[buffer].drawn < FRAMES_IN_USE) {
        rspq_wait();
    }
    return buffer;
}

int manual_cache_reserve (int lines) {
    int count = (lines + BLOCK_IMAGE_SIZE - 1) / BLOCK_IMAGE_SIZE;
    free_buffers();
    while (look_make_room());
    while (buffer_count < count && add_buffer(true) >= 0);
    return buffer_count * BLOCK_IMAGE_SIZE;
}

/** Get the memory for all of the first page before its first read, or it is read again in smaller bands. Returns false after a change to those. */
static bool reserve_page (void) {
    int needed = 0;
    for (int i = 0; i < want_count; i++) {
        needed += wants[i].want == MANUAL_NEEDED;
    }
    if (needed == 0) {
        return true;        // Nobody looks at it
    }
    leave_memory_for_scene(needed);
    while (buffer_count < needed) {
        if (add_buffer(true) < 0 && !look_make_room()) {
            return !use_smaller_bands();
        }
    }
    return true;
}

static bool start_reading (int buffer) {
    const band_t *key = &buffers[buffer].key;
    const manual_picture_t *picture = manual_file_get(key->sheet, key->part);
    async_file_t *file = picture ? manual_file_use(key->sheet) : NULL;
    if (!file) {
        return false;
    }
    int size = manual_cache_band_height(picture) / picture->strip_lines * picture->strip_bytes;
    int first = key->band * size;
    // If the card is busy, polling starts the read.
    async_file_read(file, picture->offset + first, buffers[buffer].data, MIN(size, picture->size - first));
    return true;
}

void manual_cache_continue (void) {
    async_file_t *file = reading >= 0 ? manual_file_use(buffers[reading].key.sheet) : NULL;
    if (file) {
        async_file_poll(file);
    }
}

manual_cache_state_t manual_cache_poll (void) {
    finish_reading();
    if (buffer_count == 0 && !reserve_page()) {
        return MANUAL_CACHE_OK;     // The next frame asks for the smaller bands
    }
    for (int i = 0; i < want_count && reading < 0; i++) {
        bool needed = wants[i].want == MANUAL_NEEDED;
        if (wants[i].want == MANUAL_KEEP || find_buffer(&wants[i].key) >= 0) {
            continue;
        }
        if (failures >= TRIES_MAX && is_same(&failed, &wants[i].key)) {
            return needed ? MANUAL_CACHE_UNREADABLE : MANUAL_CACHE_OK;
        }
        int buffer = get_buffer(i);
        if (buffer < 0 && needed && use_smaller_bands()) {
            return MANUAL_CACHE_OK;
        }
        if (buffer < 0) {
            return needed ? MANUAL_CACHE_NO_MEMORY : MANUAL_CACHE_OK;
        }
        buffers[buffer].key = wants[i].key;
        buffers[buffer].ready = false;
        reading = buffer;
        if (!start_reading(buffer)) {
            fail();
            break;      // The same one again in the next frame
        }
    }
    return MANUAL_CACHE_OK;
}

void manual_cache_retry (void) {
    failures = 0;
    manual_file_retry();
}

void manual_cache_draw_again (void) {
    for (int i = 0; i < buffer_count; i++) {
        if (buffers[i].drawn == frame - 1) {
            buffers[i].drawn = frame;
        }
    }
}

void *manual_cache_get (int sheet, manual_part_t part, int band, uint32_t *serial) {
    band_t key = make_key(sheet, part, band);
    int buffer = find_buffer(&key);
    if (buffer < 0 || !buffers[buffer].ready) {
        return NULL;
    }
    buffers[buffer].drawn = frame;
    *serial = buffers[buffer].serial;
    return buffers[buffer].data;
}
