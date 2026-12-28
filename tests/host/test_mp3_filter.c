/* The RSP can't run here. This does what rsp_mp3.S does, with its window and with the slots of mp3_filter.c, and compares with minimp3.
   make FLAGS=-DMP3_CHECK compares the RSP itself. */

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int rsp_ucode_t;
#define DEFINE_RSP_UCODE(name)                  static rsp_ucode_t name
#define PhysicalAddr(data)                      ((void *)(data))
#define rspq_overlay_register(ucode)            (*(ucode) = 1)
#define rspq_highpri_sync()                     ((void)0)
#define rspq_highpri_begin()                    ((void)0)
#define rspq_highpri_end()                      ((void)0)
#define rspq_write(overlay, command, before, slots, out, flags) filter(before, slots, out, flags)
#define data_cache_hit_writeback(data, size)    ((void)0)

static int16_t window[4][16][8];

static void read_window (void) {
    FILE *f = fopen("src/menu/rsp_mp3.S", "r");
    assert(f);
    char line[200];
    while (fgets(line, sizeof(line), f) && strncmp(line, "WINDOW:", 7) != 0) { }
    for (int row = 0; row < 4 * 16; row++) {
        int16_t *v = window[row / 16][row % 16];
        assert(fgets(line, sizeof(line), f) && sscanf(line, " .half %hd, %hd, %hd, %hd, %hd, %hd, %hd, %hd",
            v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7) == 8);
    }
    fclose(f);
}

static void filter (const int16_t *before, const int16_t *new_slots, int16_t *out, int flags) {
    int16_t slots[33][32];
    memcpy(slots, before, 15 * sizeof(slots[0]));
    memcpy(slots + 15, new_slots, 18 * sizeof(slots[0]));
    int stride = flags & 1 ? 2 : 1;
    for (int slot = 0; slot < 18; slot++) {
        for (int i = 0; i < 32; i++) {
            int place = i % 16;
            int64_t sum = 0x8000;
            for (int row = 0; row < 16; row++) {
                const int16_t *values = slots[15 + slot - row];
                int value = values[row % 2 && i != 0 ? 16 + place : place];
                sum += 2LL * value * window[i / 8][row][i % 8] * (row >= 6 && row <= 9 ? 3 : 1);
            }
            sum >>= 16;
            int sample = i == 16 ? 16 : i < 16 ? i : 48 - i;
            out[(slot * 32 + sample) * stride + (flags >> 1)] = sum > INT16_MAX ? INT16_MAX : sum < INT16_MIN ? INT16_MIN : sum;
        }
    }
}

#include "mp3_filter.c"

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD     // Like on the N64
#include <minimp3/minimp3.h>

static float bands[2 * 576];

/** Bands of different loudness, and all of them together never louder than a song can be. */
static void make_bands (float loudness) {
    for (int channel = 0; channel < 2; channel++) {
        for (int band = 0; band < 32; band++) {
            for (int i = 0; i < 18; i++) {
                bands[channel * 576 + band * 18 + i] = loudness / (2 + band) * (rand() % 2001 - 1000) / 1000.0f;
            }
        }
    }
}

static int compare (int channels, int out_channels) {
    static float before[15 * 64], work[33 * 64], copy[2 * 576];
    int16_t expected[2 * 576], out[2 * 576 + 2];
    int worst = 0;
    memset(before, 0, sizeof(before));
    mp3_filter_reset();
    for (int piece = 0; piece < 200; piece++) {
        make_bands(piece / 400.0f);
        memcpy(copy, bands, sizeof(bands));
        mp3d_synth_granule(before, copy, 18, channels, expected, work);
        for (int channel = 0; channel < channels; channel++) mp3d_DCT_II(bands + channel * 576, 18);
        out[576 * out_channels] = 1234;
        mp3_filter_run(bands, channels, piece % 50 == 49 ? NULL : out, out_channels);
        assert(out[576 * out_channels] == 1234);
        for (int i = 0; i < 576 && piece % 50 != 49; i++) {
            for (int channel = 0; channel < out_channels; channel++) {
                int difference = abs(out[i * out_channels + channel] - expected[i * channels + (channel < channels ? channel : 0)]);
                worst = difference > worst ? difference : worst;
            }
        }
    }
    return worst;
}

int main (void) {
    read_window();
    mp3_filter_init();
    for (int channels = 1; channels <= 2; channels++) {
        for (int out_channels = 1; out_channels <= 2; out_channels++) {
            int worst = compare(channels, out_channels);
            printf("%d to %d channels: largest difference %d\n", channels, out_channels, worst);
            assert(worst > 0 && worst <= 4);
        }
    }

    // Too loud is cut off and never turns around.
    assert(to_fixed(0.5f) == 16384 && to_fixed(-0.5f) == -16384 && to_fixed(1.4f / 32768) == 1 && to_fixed(-1.6f / 32768) == -2);
    assert(to_fixed(1.0f) == INT16_MAX && to_fixed(-1.0f) == INT16_MIN && to_fixed(400.0f) == INT16_MAX && to_fixed(-400.0f) == INT16_MIN);
    assert(to_fixed(1e30f) == INT16_MAX && to_fixed(-1e30f) == INT16_MIN && to_fixed(INFINITY) == INT16_MAX && to_fixed(-INFINITY) == INT16_MIN);
    return 0;
}
