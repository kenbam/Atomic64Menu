/**
 * @file sound.c
 * @brief Sound component implementation
 * @ingroup ui_components
 *
 * Music is mixed ahead of time into a ring, so a slow SD access does not interrupt it.
 * Sound effects are added in the audio interrupt, so they are heard within two short
 * audio buffers however full the ring is.
 */

#include <malloc.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libdragon.h>

#include "../flashcart/sector_cache.h"
#include "menu_files.h"
#include "mp3_player.h"
#include "sound.h"

#define OUTPUT_FREQUENCY    (44100)
#define OUTPUT_GRANULARITY  (608)       // Samples in one audio buffer (about 14 ms)
#define OUTPUT_LATENCY      (2.0f)      // In units of 40 ms, see audio_init()
#define NUM_CHANNELS        (4)

#define RING_SAMPLES        (32768)     // About 740 ms, must be a power of two
#define RING_CHUNK          (512)       // Largest block the RSP mixes in one go

#define START_SAMPLES       (8192)      // About 190 ms. The first frames of the menu are slow

#define FADE_SAMPLES        (12288)     // About 280 ms, a multiple of RING_CHUNK
#define FADE_MARGIN         (1024)      // Left alone, the audio interrupt may be reading it

#define CARD_WORK_WAIT_POLLS (4)        // Longest wait for a step. A background has 75, so 5 s in all

#define METER_SAMPLES       (512)

#define SFX_VOICES          (3)
#define SFX_COUNT           (SFX_PICKUP + 1)
#define SFX_LONG            (16384)     // Samples. The two longer sounds have next to nothing above 11 kHz

typedef struct {
    int16_t *samples;
    int count;
    bool halved;        // Keeps every two samples as one, see get_between()
} sfx_t;

typedef struct {
    const sfx_t *sfx;
    int pos;
} sfx_voice_t;

static const char *sfx_files[SFX_COUNT] = {
    [SFX_CURSOR] = "rom:/cursorsound.wav",
    [SFX_ERROR] = "rom:/error.wav",
    [SFX_ENTER] = "rom:/enter.wav",
    [SFX_EXIT] = "rom:/back.wav",
    [SFX_SETTING] = "rom:/settings.wav",
    [SFX_INSERT] = "rom:/insert.wav",
    [SFX_PICKUP] = "rom:/pickup.wav",
};

static sfx_t sfx_bank[SFX_COUNT];
static sfx_t sfx_other[SFX_COUNT];         // Used in place of the others, if they are there
static sfx_voice_t sfx_voices[SFX_VOICES];
static int sfx_next_voice = 0;
static int16_t mix_buffer[OUTPUT_GRANULARITY * 2] __attribute__((aligned(16)));

// One stereo sample per word. The RSP writes it by DMA and the CPU only ever reads it.
static uint32_t *ring = NULL;
static volatile uint32_t ring_read = 0;
static volatile uint32_t ring_write = 0;
static volatile bool music_held = false;
static bool music_failed = false;           // Its file could not be read
static volatile bool starting = false;       // A new song gets START_SAMPLES before it is heard
static volatile uint32_t underruns = 0;
static volatile uint32_t song_end = 0;       // Where the last song ends in the ring. Running dry here is no gap

static bool bgm_meter_enabled = false;
static bool sound_initialized = false;
static bool sfx_enabled = false;

static inline int16_t clamp16 (int32_t value) {
    if (value > INT16_MAX) return INT16_MAX;
    if (value < INT16_MIN) return INT16_MIN;
    return (int16_t)value;
}

/** Each sample stands for two, with its middle between them. There is one more at each end. */
static inline int32_t get_between (const int16_t *halves, int i) {
    int nearest = (i >> 1) + 1;
    return ((3 * halves[nearest]) + halves[nearest + ((i & 1) ? 1 : -1)]) >> 2;
}

static void mix_voice (sfx_voice_t *voice, int16_t *out, int samples) {
    int count = voice->sfx->count - voice->pos;
    if (count > samples) {
        count = samples;
    }
    const int16_t *in = voice->sfx->samples;
    bool halved = voice->sfx->halved;
    for (int i = voice->pos, end = i + count; i < end; i++, out += 2) {
        int32_t s = (halved ? get_between(in, i) : in[i]) >> 1;
        out[0] = clamp16(out[0] + s);
        out[1] = clamp16(out[1] + s);
    }
    voice->pos += count;
    if (voice->pos >= voice->sfx->count) {
        voice->sfx = NULL;
    }
}

/** Runs in the audio interrupt. `out` is uncached, so sound effects are mixed in a cached buffer. */
static void fill_buffer (short *out, size_t samples) {
    uint32_t end = starting ? song_end : ring_write;
    int32_t left = music_held ? 0 : (int32_t)(end - ring_read);
    uint32_t available = left > 0 ? left : 0;
    uint32_t count = (available < samples) ? available : samples;
    uint32_t start = ring_read & (RING_SAMPLES - 1);
    uint32_t first = RING_SAMPLES - start;
    if (first > count) {
        first = count;
    }

    bool mix = false;
    for (int i = 0; i < SFX_VOICES; i++) {
        mix |= sfx_voices[i].sfx != NULL;
    }
    mix = mix && samples <= OUTPUT_GRANULARITY;
    int16_t *dst = mix ? mix_buffer : out;

    memcpy(dst, &ring[start], first * sizeof(uint32_t));
    memcpy(dst + first * 2, ring, (count - first) * sizeof(uint32_t));
    ring_read += count;

    if (count < samples) {
        memset(dst + count * 2, 0, (samples - count) * sizeof(uint32_t));
        if (count > 0 && ring_read != song_end) {
            underruns++;
        }
    }

    if (mix) {
        for (int i = 0; i < SFX_VOICES; i++) {
            if (sfx_voices[i].sfx) {
                mix_voice(&sfx_voices[i], mix_buffer, samples);
            }
        }
        memcpy(out, mix_buffer, samples * sizeof(uint32_t));
    }
}

/** Load a mono 16-bit WAV file, without the silence around the sound. */
static void sfx_load (sfx_t *sfx, const char *path) {
    FILE *f = menu_files_are_there() ? fopen(path, "rb") : NULL;
    if (!f) {
        return;
    }

    uint8_t header[12];
    uint8_t chunk[8];
    uint32_t size = 0;
    bool found = fread(header, sizeof(header), 1, f) == 1 && memcmp(header, "RIFF", 4) == 0;
    while (found && (found = fread(chunk, sizeof(chunk), 1, f) == 1)) {
        size = chunk[4] | (chunk[5] << 8) | (chunk[6] << 16) | ((uint32_t)chunk[7] << 24);
        if (memcmp(chunk, "data", 4) == 0) {
            break;
        }
        found = fseek(f, size + (size & 1), SEEK_CUR) == 0;
    }

    int count = size / sizeof(int16_t);
    int16_t *pcm = found ? malloc(size) : NULL;
    if (!pcm || fread(pcm, sizeof(int16_t), count, f) != (size_t)count) {
        free(pcm);
        fclose(f);
        return;
    }
    fclose(f);

    int first = count, last = 0;
    for (int i = 0; i < count; i++) {
        pcm[i] = (int16_t)__builtin_bswap16((uint16_t)pcm[i]);
        if (abs(pcm[i]) > 32) {
            if (first == count) first = i;
            last = i + 1;
        }
    }
    if (last <= first) {
        free(pcm);
        return;
    }

    sfx->count = last - first;
    memmove(pcm, pcm + first, sfx->count * sizeof(int16_t));
    int kept = sfx->count;
    // They would take 208 KB of the memory without an Expansion Pak.
    if (!is_memory_expanded() && sfx->count > SFX_LONG) {
        sfx->halved = true;
        sfx->count &= ~1;
        int halves = sfx->count / 2;
        for (int i = 0; i < halves; i++) {
            pcm[i + 1] = (pcm[i * 2] + pcm[(i * 2) + 1]) >> 1;
        }
        pcm[0] = pcm[halves + 1] = 0;
        kept = halves + 2;
    }
    int16_t *trimmed = realloc(pcm, kept * sizeof(int16_t));
    sfx->samples = trimmed ? trimmed : pcm;
}

void sound_use_effects (const char *set) {
    static const char *used_set = NULL;
    if (!sound_initialized || set == used_set) {
        return;
    }
    used_set = set;
    for (int i = 0; i < SFX_COUNT; i++) {
        disable_interrupts();
        for (int j = 0; j < SFX_VOICES; j++) {
            if (sfx_voices[j].sfx == &sfx_other[i]) {
                sfx_voices[j].sfx = NULL;
            }
        }
        int16_t *old = sfx_other[i].samples;
        sfx_other[i] = (sfx_t) { 0 };
        enable_interrupts();
        free(old);
        if (set) {
            char path[48];
            snprintf(path, sizeof(path), "rom:/%s_%s", set, sfx_files[i] + strlen("rom:/"));
            sfx_load(&sfx_other[i], path);
        }
    }
}

/**
 * @brief Initialize the sound system.
 */
void sound_init (void) {
    if (sound_initialized) {
        return;
    }

    audio_init(OUTPUT_FREQUENCY, OUTPUT_LATENCY);
    mixer_init(NUM_CHANNELS);
    audio_set_buffer_granularity(OUTPUT_GRANULARITY);
    wav64_init_compression(1);
    mp3player_mixer_init();

    ring = memalign(16, RING_SAMPLES * sizeof(uint32_t));
    assertf(ring, "Out of memory for the music buffer");
    data_cache_hit_invalidate(ring, RING_SAMPLES * sizeof(uint32_t));
    ring_read = ring_write = 0;
    music_held = false;
    starting = false;

    for (int i = 0; i < SFX_COUNT; i++) {
        // Two of them are only for the 3D scenes, which need the Expansion Pak.
        if (is_memory_expanded() || (i != SFX_INSERT && i != SFX_PICKUP)) {
            sfx_load(&sfx_bank[i], sfx_files[i]);
        }
    }

    sound_initialized = true;
    audio_set_buffer_callback(fill_buffer);
    audio_write_silence();
}

/**
 * @brief Enable or disable sound effects.
 * 
 * @param state True to enable, false to disable.
 */
void sound_use_sfx (bool state) {
    sfx_enabled = state;
}

/**
 * @brief Play a sound effect.
 * 
 * @param sfx The sound effect to play.
 */
void sound_play_effect (sound_effect_t sfx) {
    if (!sfx_enabled || !sound_initialized || (unsigned)sfx >= SFX_COUNT || !sfx_bank[sfx].samples) {
        return;
    }
    const sfx_t *sound = sfx_other[sfx].samples ? &sfx_other[sfx] : &sfx_bank[sfx];

    disable_interrupts();
    sfx_voice_t *voice = NULL;
    for (int i = 0; i < SFX_VOICES; i++) {
        // Repeating a sound restarts it, so holding a direction does not get louder.
        if (sfx_voices[i].sfx == sound) {
            voice = &sfx_voices[i];
        }
    }
    if (!voice) {
        voice = &sfx_voices[sfx_next_voice];
        sfx_next_voice = (sfx_next_voice + 1) % SFX_VOICES;
    }
    voice->sfx = sound;
    voice->pos = 0;
    enable_interrupts();
}

/**
 * @brief Deinitialize the sound system.
 */
void sound_deinit (void) {
    if (!sound_initialized) {
        return;
    }
    sound_initialized = false;

    audio_set_buffer_callback(NULL);
    audio_close();
    mixer_close();

    memset(sfx_voices, 0, sizeof(sfx_voices));
    for (int i = 0; i < SFX_COUNT; i++) {
        free(sfx_bank[i].samples);
        sfx_bank[i] = (sfx_t){0};
    }
    free(ring);
    ring = NULL;
}

/**
 * @brief Mix music ahead of time. Call it often, also inside long operations.
 */
void sound_poll (void) {
    static uint32_t level = 0;      // After the last call
    // After a failed read it would only be noise. Sound effects go on.
    if (!sound_initialized || music_held || music_failed) {
        return;
    }
    if (!mixer_ch_playing(SOUND_MP3_PLAYER_CHANNEL)) {
        starting = false;   // A song can be shorter than START_SAMPLES
        song_end = ring_write;
        return;
    }

    // A frame at 60 fps plays about 1.5 chunks, so two fill the ring slowly, and menu_run() can leave some frames out.
    // Decoding is slow, so hurry only when it is about to run dry.
    uint32_t filled = ring_write - ring_read;
    if (filled == 0) {
        song_end = ring_write;
    }
    if (ring_write == song_end) {
        starting = true;
    }
    uint32_t free_samples = RING_SAMPLES - filled;
    uint32_t chunks = (filled < 4096) ? 8 : (filled < 8192) ? 4 : 2;
    if (chunks > free_samples / RING_CHUNK) {
        chunks = free_samples / RING_CHUNK;
    }

    // A song that is read can't have a start screen drawn in between: libdragon stops the console for drawing inside the mixer.
    sector_cache_hold_step(true);
    uint32_t enough = (level < 2048) ? 2048 : (level > RING_SAMPLES / 2) ? RING_SAMPLES / 2 : level;
    uint32_t start = TICKS_READ();
    for (uint32_t i = 0; i < chunks; i++) {
        // With enough music the second chunk can wait if the first one was slow.
        if (i > 0 && filled >= RING_SAMPLES / 2 && TICKS_SINCE(start) >= TICKS_FROM_MS(3)) {
            break;
        }
        // Filling up in one go would cost a frame. But what was played since the last call comes back, or slow frames empty it.
        if (i > 0 && ring_write - ring_read >= enough && TICKS_SINCE(start) >= TICKS_FROM_MS(8)) {
            break;
        }
        uint32_t *chunk = &ring[ring_write & (RING_SAMPLES - 1)];
        uint32_t failures = sector_cache_get_failures();
        mixer_poll((int16_t *)chunk, RING_CHUNK);
        if (sector_cache_get_failures() != failures) {
            music_failed = true;    // This chunk is noise
            break;
        }
        data_cache_hit_invalidate(chunk, RING_CHUNK * sizeof(uint32_t));
        ring_write += RING_CHUNK;
    }
    sector_cache_hold_step(false);
    level = ring_write - ring_read;
    if (ring_write - ring_read >= START_SAMPLES) {
        starting = false;
    }
}

bool sound_is_low (void) {
    return ring_write - ring_read < RING_SAMPLES / 2;
}

bool sound_is_almost_low (void) {
    return ring_write - ring_read < (RING_SAMPLES / 2) + (2 * RING_CHUNK);
}

/**
 * @brief Mix music only if less than half of the ring is left, and not after it was faded out.
 */
void sound_poll_if_low (void) {
    if (ring_write != song_end && sound_is_low()) {
        sound_poll();
    }
}

bool sound_music_needs_time (void) {
    return sound_initialized && !music_held && !music_failed && ring_write != song_end
        && ring_write - ring_read < RING_SAMPLES / 2 && mixer_ch_playing(SOUND_MP3_PLAYER_CHANNEL);
}

bool sound_allows_card_work (int *waited) {
    if (sound_music_needs_time() && *waited < CARD_WORK_WAIT_POLLS) {
        (*waited)++;
        return false;
    }
    *waited = 0;
    return true;
}

bool sound_music_take_failure (void) {
    bool failed = music_failed;
    music_failed = false;
    return failed;
}

/**
 * @brief Drop the music that was mixed but not heard yet.
 */
void sound_music_flush (void) {
    disable_interrupts();
    ring_read = ring_write;
    music_held = false;
    starting = false;
    enable_interrupts();
}

/**
 * @brief Fade out the music that was mixed already, so the next song can load meanwhile.
 */
void sound_music_fade_out (void) {
    if (!sound_initialized || music_held) {
        sound_music_flush();
        song_end = ring_write;
        return;
    }

    disable_interrupts();
    if (starting) {
        // The new song was never heard, but the end of the one before it still is.
        if ((int32_t)(song_end - ring_read) > 0) {
            ring_write = song_end;
        } else {
            ring_read = song_end = ring_write;
        }
        enable_interrupts();
        return;
    }
    uint32_t start = ring_read;
    if (ring_write - start > FADE_SAMPLES) {
        // The RSP writes whole chunks, so the end has to stay on a chunk boundary.
        ring_write = (start + FADE_SAMPLES) & ~(RING_CHUNK - 1);
    }
    uint32_t end = ring_write;
    song_end = end;
    enable_interrupts();

    if (end - start <= FADE_MARGIN) {
        return;
    }
    start += FADE_MARGIN;
    int32_t step = (1 << 24) / (int32_t)(end - start);
    int32_t gain = 1 << 24;
    for (uint32_t i = start; i != end; i++) {
        uint32_t s = ring[i & (RING_SAMPLES - 1)];
        int32_t g = gain >> 12;
        int32_t l = ((int16_t)(s >> 16) * g) >> 12;
        int32_t r = ((int16_t)(s & 0xFFFF) * g) >> 12;
        ring[i & (RING_SAMPLES - 1)] = ((uint32_t)l << 16) | (r & 0xFFFF);
        gain -= step;
    }
    // A dirty cache line would overwrite what the RSP puts here later.
    data_cache_hit_writeback_invalidate(ring, RING_SAMPLES * sizeof(uint32_t));
}

/**
 * @brief Pause or resume the music without losing its position.
 */
void sound_music_hold (bool hold) {
    music_held = hold;
}

/**
 * @brief Number of times the music ran dry, for the performance trace.
 */
uint32_t sound_get_underruns (void) {
    return underruns;
}

/**
 * @brief Measure the music that is being heard now.
 */
bool sound_bgm_meter_get (sound_bgm_meter_t *meter) {
    if (!bgm_meter_enabled || !meter || !sound_initialized || music_held) {
        return false;
    }

    uint32_t read = ring_read;
    if (ring_write - read < METER_SAMPLES) {
        return false;
    }

    int32_t peak_l = 0, peak_r = 0, sum_l = 0, sum_r = 0;
    for (uint32_t i = 0; i < METER_SAMPLES; i++) {
        uint32_t s = ring[(read + i) & (RING_SAMPLES - 1)];
        int32_t l = abs((int16_t)(s >> 16));
        int32_t r = abs((int16_t)(s & 0xFFFF));
        if (l > peak_l) peak_l = l;
        if (r > peak_r) peak_r = r;
        sum_l += l;
        sum_r += r;
    }

    const float scale = 1.0f / 32768.0f;
    *meter = (sound_bgm_meter_t) {
        .peak_l = peak_l * scale,
        .peak_r = peak_r * scale,
        .avg_l = sum_l * scale / METER_SAMPLES,
        .avg_r = sum_r * scale / METER_SAMPLES,
        .valid = true,
    };
    return true;
}

void sound_bgm_meter_enable (bool enabled) {
    bgm_meter_enabled = enabled;
}
