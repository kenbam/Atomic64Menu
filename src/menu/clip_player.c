/**
 * @file clip_player.c
 * @brief Plays a short silent video of a game in place of its box art
 * @ingroup menu
 *
 * After the header, each frame has a palette of 256 colors and one byte per pixel, filled up to 16 KB. Two frames make a
 * chunk. A chunk is as large as a cluster on most cards, so that it takes one command to read.
 */

#include <malloc.h>
#include <stdio.h>
#include <sys/stat.h>

#include <libdragon.h>

#include "canvas.h"
#include "clip_player.h"
#include "flashcart/async_file.h"
#include "sound.h"
#include "utils/utils.h"

#define CLIP_MAGIC          (0x434C5031)    /**< "CLP1" */
#define FRAME_SIZE          (16 * 1024)
#define CHUNK_FRAMES        (2)
#define CHUNK_SIZE          (CHUNK_FRAMES * FRAME_SIZE)     /**< The header has a whole one */
#define PALETTE_COLORS      (256)
#define PALETTE_SIZE        (PALETTE_COLORS * sizeof(uint16_t))
#define FIRST_WAIT_MS       (1200)
#define ART_MS              (4000)
#define FADE_MS             (300)

typedef struct {
    uint32_t magic;
    uint16_t width;
    uint16_t height;
    uint16_t frame_count;
    uint16_t fps;
} header_t;

static FILE *file = NULL;
static header_t header;
static async_file_t async;
static uint8_t *chunks[2];
static int shown;
static int chunk;           // Number of the one that is shown, or -1
static int loading;         // Number of the one that goes into the other buffer, or -1
static int in_use = 0;      // The RDP may still read the other buffer, which was drawn before
static int frame;           // -1 while the box art has its turn
static uint32_t start;      // Of the clip, or of the turn of the box art
static uint32_t turn_ms;

static void release_buffer (void *arg) {
    in_use--;
}

/** Continue to load a chunk into the buffer that isn't shown. */
static background_read_state_t load_chunk (int number) {
    if (loading != number) {
        loading = -1;
        async_file_cancel(&async);
        if (in_use > 0 || !async_file_read(&async, (number + 1) * CHUNK_SIZE, chunks[!shown], CHUNK_SIZE)) {
            return BACKGROUND_READ_RUNNING;
        }
        loading = number;
    }
    return async_file_poll(&async);
}

static void show_loaded_chunk (void) {
    shown = !shown;
    chunk = loading;
    loading = -1;
    in_use++;
    canvas_call_deferred(release_buffer, NULL);
}

void clip_player_open (const char *storage_prefix, uint64_t check_code) {
    clip_player_close();

    char path[96];
    snprintf(path, sizeof(path), "%smenu/previews/%X/%016llX.clip", storage_prefix,
        (unsigned int)(check_code >> 60), (unsigned long long)check_code);
    file = fopen(path, "rb");
    if (!file) {
        return;
    }
    setbuf(file, NULL);
    async_file_open(&async, file, path);

    struct stat info; // A file that was only copied in part has the wrong size
    if (fread(&header, sizeof(header), 1, file) != 1 || header.magic != CLIP_MAGIC
        || header.width == 0 || header.width % 8 != 0 || header.height == 0
        || PALETTE_SIZE + (header.width * header.height) > FRAME_SIZE
        || header.frame_count == 0 || header.fps == 0 || header.fps > 60
        || fstat(fileno(file), &info) != 0 || info.st_size != CHUNK_SIZE + (header.frame_count * FRAME_SIZE)) {
        clip_player_close();
        return;
    }

    for (int i = 0; i < 2; i++) {
        chunks[i] = memalign(16, CHUNK_SIZE);
        if (!chunks[i]) {
            clip_player_close();
            return;
        }
    }
    chunk = -1;
    loading = -1;
    clip_player_restart();
}

void clip_player_restart (void) {
    frame = -1;
    start = TICKS_READ();
    turn_ms = FIRST_WAIT_MS;
}

void clip_player_poll (void) {
    if (!file) {
        return;
    }

    uint32_t elapsed_ms = TICKS_TO_MS(TICKS_SINCE(start));
    int next = 0;
    if (frame < 0) {
        if (elapsed_ms < turn_ms) {
            if (chunk != 0) {
                load_chunk(0);
            }
            return;
        }
    } else {
        next = (elapsed_ms * header.fps) / 1000;
        if (next == frame) {
            int following = chunk + 1;
            if (following * CHUNK_FRAMES < header.frame_count) {
                load_chunk(following);
            }
            return;
        }
        if (next >= header.frame_count) {
            frame = -1;
            start = TICKS_READ();
            turn_ms = ART_MS;
            return;
        }
    }

    bool first = frame < 0;
    if (next / CHUNK_FRAMES != chunk) {
        sound_poll_if_low();
        switch (load_chunk(next / CHUNK_FRAMES)) {
            case BACKGROUND_READ_DONE:
                show_loaded_chunk();
                break;
            case BACKGROUND_READ_RUNNING:
                return;     // Keep showing the last frame
            default:
                clip_player_close();
                return;
        }
    }
    frame = next;
    if (first) {
        start = TICKS_READ();
    }
}

typedef struct {
    area_t area;
    uint8_t *data;
    uint32_t start;         // Another clip can use the same memory
    int frame;              // And so can a later frame
    int width, height;
    int alpha;
} picture_t;

static void draw_picture (const void *arg, const area_t *part) {
    const picture_t *it = arg;
    surface_t surface = surface_make_linear(it->data + PALETTE_SIZE, FMT_CI8, it->width, it->height);
    const area_t *area = &it->area;

    rdpq_set_mode_standard();
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_set_prim_color(RGBA32(0, 0, 0, it->alpha));
    rdpq_fill_rectangle(area->x0, area->y0, area->x1, area->y1);
    rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, TEX0), (0, 0, 0, PRIM)));
    rdpq_mode_tlut(TLUT_RGBA16);
    rdpq_tex_upload_tlut((uint16_t *)it->data, 0, PALETTE_COLORS);
    rdpq_tex_blit(&surface, (area->x0 + area->x1 - it->width) / 2, (area->y0 + area->y1 - it->height) / 2, NULL);
}

void clip_player_draw (int x, int y, int width, int height) {
    if (!file || frame < 0) {
        return;
    }

    int elapsed_ms = TICKS_TO_MS(TICKS_SINCE(start));
    int left_ms = ((header.frame_count * 1000) / header.fps) - elapsed_ms;
    picture_t picture = {
        .area = { x, y, x + width, y + height },
        .data = chunks[shown] + ((frame % CHUNK_FRAMES) * FRAME_SIZE),
        .start = start,
        .frame = frame,
        .width = header.width,
        .height = header.height,
        .alpha = (MAX(0, MIN(FADE_MS, MIN(elapsed_ms, left_ms))) * 255) / FADE_MS,
    };
    canvas_custom(picture.area, draw_picture, &picture, sizeof(picture));
}

bool clip_player_is_open (void) {
    return file != NULL;
}

bool clip_player_get_picture (surface_t *picture, uint16_t **palette) {
    if (!file || chunk < 0) {
        return false;
    }
    int in_chunk = frame < 0 ? CHUNK_FRAMES - 1 : frame % CHUNK_FRAMES;
    uint8_t *data = chunks[shown] + (in_chunk * FRAME_SIZE);
    *palette = (uint16_t *)data;
    *picture = surface_make_linear(data + PALETTE_SIZE, FMT_CI8, header.width, header.height);
    return true;
}

void clip_player_close (void) {
    if (file) {
        async_file_cancel(&async);
        fclose(file);
        file = NULL;
    }
    for (int i = 0; i < 2; i++) {
        if (chunks[i]) {
            // The RDP may still draw from it.
            canvas_call_deferred(free, chunks[i]);
        }
        chunks[i] = NULL;
    }
    frame = -1;
}
