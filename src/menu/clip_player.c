/**
 * @file clip_player.c
 * @brief Plays a short silent video of a game in place of its box art
 * @ingroup menu
 *
 * After a header of one sector, each frame has a palette of 256 colors and one byte per pixel, filled up to whole sectors.
 */

#include <malloc.h>
#include <stdio.h>

#include <libdragon.h>

#include "clip_player.h"
#include "sound.h"
#include "utils/utils.h"

#define CLIP_MAGIC          (0x434C5031)    /**< "CLP1" */
#define SECTOR_SIZE         (512)
#define PALETTE_COLORS      (256)
#define PALETTE_SIZE        (PALETTE_COLORS * sizeof(uint16_t))
#define MAX_WIDTH           (160)
#define MAX_HEIGHT          (120)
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
static size_t frame_size;
static uint8_t *frames[2];  // The RDP may still read the one that was drawn last
static int shown;
static int frame;           // -1 while the box art has its turn
static uint32_t start;      // Of the clip, or of the turn of the box art
static uint32_t turn_ms;

static bool read_frame (int number) {
    uint8_t *buffer = frames[!shown];
    if (fseek(file, SECTOR_SIZE + (number * frame_size), SEEK_SET) != 0 || fread(buffer, frame_size, 1, file) != 1) {
        return false;
    }
    data_cache_hit_writeback(buffer, frame_size);
    shown = !shown;
    frame = number;
    return true;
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

    if (fread(&header, sizeof(header), 1, file) != 1 || header.magic != CLIP_MAGIC
        || header.width == 0 || header.width > MAX_WIDTH || header.width % 8 != 0
        || header.height == 0 || header.height > MAX_HEIGHT
        || header.frame_count == 0 || header.fps == 0 || header.fps > 60) {
        clip_player_close();
        return;
    }

    frame_size = ALIGN(PALETTE_SIZE + (header.width * header.height), SECTOR_SIZE);
    for (int i = 0; i < 2; i++) {
        frames[i] = memalign(16, frame_size);
        if (!frames[i]) {
            clip_player_close();
            return;
        }
    }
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
            return;
        }
    } else {
        next = (elapsed_ms * header.fps) / 1000;
        if (next == frame) {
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
    sound_poll_if_low();
    if (!read_frame(next)) {
        clip_player_close();
    } else if (first) {
        start = TICKS_READ();
    }
}

void clip_player_draw (int x, int y, int width, int height) {
    if (!file || frame < 0) {
        return;
    }

    int elapsed_ms = TICKS_TO_MS(TICKS_SINCE(start));
    int left_ms = ((header.frame_count * 1000) / header.fps) - elapsed_ms;
    int alpha = (MAX(0, MIN(FADE_MS, MIN(elapsed_ms, left_ms))) * 255) / FADE_MS;
    uint8_t *data = frames[shown];
    surface_t surface = surface_make_linear(data + PALETTE_SIZE, FMT_CI8, header.width, header.height);

    rdpq_mode_push();
        rdpq_set_mode_standard();
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
        rdpq_set_prim_color(RGBA32(0, 0, 0, alpha));
        rdpq_fill_rectangle(x, y, x + width, y + height);
        rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, TEX0), (0, 0, 0, PRIM)));
        rdpq_mode_tlut(TLUT_RGBA16);
        rdpq_tex_upload_tlut((uint16_t *)data, 0, PALETTE_COLORS);
        rdpq_tex_blit(&surface, x + ((width - header.width) / 2), y + ((height - header.height) / 2), NULL);
    rdpq_mode_pop();
}

void clip_player_close (void) {
    if (file) {
        fclose(file);
        file = NULL;
    }
    if (frames[0]) {
        rspq_wait();
    }
    for (int i = 0; i < 2; i++) {
        free(frames[i]);
        frames[i] = NULL;
    }
    frame = -1;
}
