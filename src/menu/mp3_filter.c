/**
 * @file mp3_filter.c
 * @brief The last step of the MP3 decoder, on the RSP
 * @ingroup menu
 */

#include <string.h>

#include <libdragon.h>

#include "mp3_filter.h"

#define SLOTS           (18)
#define SLOTS_BEFORE    (15)        // The RSP also reads these again
#define BANDS           (32)

#define FLAG_STEREO     (1)
#define FLAG_SECOND     (2)

DEFINE_RSP_UCODE(rsp_mp3);

static uint32_t overlay = 0;
static int16_t slots[2][2][SLOTS][BANDS] __attribute__((aligned(16)));      // The last call, and the one before it
static int last = 0;

void mp3_filter_init (void) {
    if (!overlay) {
        overlay = rspq_overlay_register(&rsp_mp3);
    }
}

void mp3_filter_reset (void) {
    rspq_highpri_sync();
    memset(slots, 0, sizeof(slots));
    data_cache_hit_writeback(slots, sizeof(slots));
}

/** The loudest songs reach two thirds of the range. A damaged file can hold anything. */
static inline int16_t to_fixed (float value) {
    // Added to this, a number is rounded and ends up in the lowest bits. A conversion of a large one would stop the console.
    union { float f; int32_t bits; } zero = { .f = 12582912.0f }, sum = { .f = value * 32768.0f + zero.f };
    int32_t fixed = (int32_t)((uint32_t)sum.bits - (uint32_t)zero.bits);
    if (__builtin_expect(fixed != (int16_t)fixed, 0)) {
        return sum.bits < zero.bits ? INT16_MIN : INT16_MAX;
    }
    return fixed;
}

void mp3_filter_run (const float *bands, int channels, int16_t *out, int out_channels) {
    rspq_highpri_sync();        // It can still read the slots from two calls ago.
    last ^= 1;
    for (int channel = 0; channel < channels; channel++) {
        const float *in = bands + channel * SLOTS * BANDS;
        for (int i = 0; i < SLOTS; i++) {
            int16_t *slot = slots[last][channel][i];
            for (int j = 0; j < BANDS / 2; j++) {
                slot[j] = to_fixed(in[(16 + j) * SLOTS + i]);
            }
            slot[16] = to_fixed(in[i]);
            for (int j = 1; j < BANDS / 2; j++) {
                slot[16 + j] = to_fixed(in[(16 - j) * SLOTS + i]);
            }
        }
    }
    data_cache_hit_writeback(slots[last], sizeof(slots[last]));
    if (!out) {
        return;
    }

    rspq_highpri_begin();
    for (int i = 0; i < out_channels; i++) {
        int channel = i < channels ? i : 0;
        rspq_write(overlay, 0, PhysicalAddr(slots[last ^ 1][channel][SLOTS - SLOTS_BEFORE]), PhysicalAddr(slots[last][channel]),
            PhysicalAddr(out), (out_channels == 2 ? FLAG_STEREO : 0) | (i ? FLAG_SECOND : 0));
    }
    rspq_highpri_end();
}
