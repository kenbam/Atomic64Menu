/**
 * @file mp3_decoder.c
 * @brief Decodes an MP3 in pieces of 576 samples, half of a frame
 * @ingroup menu
 *
 * A whole frame takes longer than a picture at 60 fps. This is mp3dec_decode_frame() of minimp3 with a break between both halves,
 * and with the last step on the RSP.
 */

#include <string.h>

#define MINIMP3_IMPLEMENTATION
#include "mp3_decoder.h"
#include "mp3_filter.h"
#include <minimp3/minimp3_ex.h>

_Static_assert(MP3_FRAME_BYTES_MAX == MAX_FREE_FORMAT_FRAME_SIZE, "The largest frame of minimp3");

// What the second half needs from the first
static struct {
    int pieces;         // Left to decode
    int piece;
    int channels;
    bs_t bits;
    uint8_t data[MAX_BITRESERVOIR_BYTES + MAX_L3_FRAME_PAYLOAD_BYTES];
    L3_gr_info_t info[4];
    uint8_t scale_positions[2][39];
} frame;

size_t mp3_decoder_get_tag_size (const uint8_t *data, size_t size) {
    return mp3dec_skip_id3v2(data, size);
}

uint32_t mp3_decoder_get_frames (const uint8_t *frame, int size) {
    uint32_t frames;
    int delay, padding;
    return mp3dec_check_vbrtag(frame, size, &frames, &delay, &padding) > 0 ? frames : 0;
}

void mp3_decoder_reset (void) {
    frame.pieces = 0;
}

bool mp3_decoder_has_piece (void) {
    return frame.pieces > 0;
}

static void save_reservoir (mp3dec_t *dec) {
    int start = (frame.bits.pos + 7) / 8;
    int left = frame.bits.limit / 8 - start;
    if (left > MAX_BITRESERVOIR_BYTES) {
        start += left - MAX_BITRESERVOIR_BYTES;
        left = MAX_BITRESERVOIR_BYTES;
    }
    if (left > 0) {
        memcpy(dec->reserv_buf, frame.data + start, left);
    }
    dec->reserv = left;
}

/** The part of the data that is in earlier frames goes in front. Without it, nothing can be decoded. */
static bool join_data (mp3dec_t *dec, const bs_t *bits, int from_before) {
    int size = (bits->limit - bits->pos) / 8;
    int have = MINIMP3_MIN(dec->reserv, from_before);
    memcpy(frame.data, dec->reserv_buf + dec->reserv - have, have);
    memcpy(frame.data + have, bits->buf + bits->pos / 8, size);
    bs_init(&frame.bits, frame.data, have + size);
    return have == from_before;
}

bool mp3_decoder_next (mp3dec_t *dec, const uint8_t *data, int size, mp3dec_frame_info_t *info) {
    if (frame.pieces > 0) {
        info->frame_bytes = 0;
        return true;
    }
    // Without a place for samples it only looks for the frame.
    if (mp3dec_decode_frame(dec, data, size, NULL, info) == 0 || info->layer != 3) {
        return false;
    }

    const uint8_t *header = data + info->frame_offset;
    bs_t bits;
    bs_init(&bits, header + HDR_SIZE, info->frame_bytes - info->frame_offset - HDR_SIZE);
    if (HDR_IS_CRC(header)) {
        get_bits(&bits, 16);
    }
    int from_before = L3_read_side_info(&bits, frame.info, header);
    if (from_before < 0 || bits.pos > bits.limit) {
        mp3dec_init(dec);
        return false;
    }
    if (!join_data(dec, &bits, from_before)) {
        save_reservoir(dec);
        return false;
    }
    memset(frame.scale_positions, 0, sizeof(frame.scale_positions));
    frame.channels = info->channels;
    frame.piece = 0;
    frame.pieces = HDR_TEST_MPEG1(header) ? 2 : 1;
    return true;
}

#ifdef MP3_CHECK
// make FLAGS=-DMP3_CHECK compares every sample of the RSP with the filter of minimp3.
#include <libdragon.h>
#define CHECK_DIFFERENCE    (4)

static int16_t expected[MP3_PIECE_SAMPLES * 2];
static bool is_in_range;

static void begin_check (const mp3dec_t *dec, const mp3dec_scratch_t *scratch) {
    static float before[15 * 64], bands[2 * MP3_PIECE_SAMPLES], work[33 * 64];
    static int pieces_in_range;
    if (dec->qmf_state[0] == 0.0f) {
        memset(before, 0, sizeof(before));
    }
    memcpy(bands, scratch->grbuf, sizeof(bands));
    mp3d_synth_granule(before, bands, 18, frame.channels, expected, work);
    // What is louder than the range is cut off at different points.
    bool is_loud = false;
    for (int i = 0; i < frame.channels * MP3_PIECE_SAMPLES; i++) {
        is_loud |= !(bands[i] > -1.0f && bands[i] < 1.0f);
    }
    pieces_in_range = is_loud ? 0 : pieces_in_range + 1;
    is_in_range = pieces_in_range > 1;
}

static void end_check (const int16_t *out, int channels) {
    static uint32_t pieces, worst;
    rspq_highpri_sync();
    for (int i = 0; out && i < MP3_PIECE_SAMPLES * channels; i++) {
        int from = i / channels * frame.channels + (frame.channels == 2 ? i % channels : 0);
        uint32_t difference = abs(out[i] - expected[from]);
        assertf(!is_in_range || difference <= CHECK_DIFFERENCE, "MP3: sample %d is %d, not %d", i, out[i], expected[from]);
        worst = is_in_range && difference > worst ? difference : worst;
    }
    if (++pieces % 500 == 0) {
        debugf("MP3 check: %lu pieces, largest difference %lu\n", pieces, worst);
    }
}
#endif

void mp3_decoder_decode (mp3dec_t *dec, int16_t *out, int channels) {
    mp3dec_scratch_t scratch;

    memset(scratch.grbuf, 0, sizeof(scratch.grbuf));
    memcpy(scratch.ist_pos, frame.scale_positions, sizeof(scratch.ist_pos));
    scratch.bs = frame.bits;
    L3_decode(dec, &scratch, frame.info + frame.piece * frame.channels, frame.channels);
    frame.bits = scratch.bs;
    memcpy(frame.scale_positions, scratch.ist_pos, sizeof(scratch.ist_pos));
    frame.piece++;
    if (--frame.pieces == 0) {
        save_reservoir(dec);
    }

#ifdef MP3_CHECK
    begin_check(dec, &scratch);
#endif
    for (int channel = 0; channel < frame.channels; channel++) {
        mp3d_DCT_II(scratch.grbuf[channel], 18);
    }
    // minimp3 clears this when it has to start again after damage. Nothing else uses it here.
    if (dec->qmf_state[0] == 0.0f) {
        dec->qmf_state[0] = 1.0f;
        mp3_filter_reset();
    }
    mp3_filter_run(scratch.grbuf[0], frame.channels, out, channels);
#ifdef MP3_CHECK
    end_check(out, channels);
#endif
}
