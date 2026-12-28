/* Between two songs, the new one needs a reserve before it is heard, and the end of a song is no gap. */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*audio_callback_t) (short *out, size_t samples);
static audio_callback_t play;
static bool plays = false;
static int16_t mixed = 1000;      // What the song sounds like

#define TICKS_READ()            (0u)
#define TICKS_SINCE(start)      ((void)(start), 0u)
#define TICKS_FROM_MS(ms)       ((ms) * 1u)
#define disable_interrupts()    ((void)0)
#define enable_interrupts()     ((void)0)
#define assertf(x, ...)         assert(x)
#define data_cache_hit_invalidate(data, size)           ((void)0)
#define data_cache_hit_writeback_invalidate(data, size) ((void)0)
static void audio_init (int frequency, float latency) {}
static void audio_close (void) {}
static void audio_set_buffer_granularity (int samples) {}
static void audio_set_buffer_callback (audio_callback_t callback) { play = callback; }
static void audio_write_silence (void) {}
static void mixer_init (int channels) {}
static void mixer_close (void) {}
static bool mixer_ch_playing (int channel) { return plays; }
static void mixer_poll (int16_t *out, int samples) {
    for (int i = 0; i < samples * 2; i++) out[i] = mixed;
}
static void wav64_init_compression (int level) {}
static bool expanded = true;
static bool is_memory_expanded (void) { return expanded; }

#define __builtin_bswap16(value) (value)     // The N64 has the other byte order
#include "sound.c"

void sector_cache_hold_step (bool hold) {}
uint32_t sector_cache_get_failures (void) { return 0; }
static bool has_files = false;
bool menu_files_are_there (void) { return has_files; }
void mp3player_mixer_init (void) {}

static short heard[OUTPUT_GRANULARITY * 2];

static void hear (void) {
    play(heard, OUTPUT_GRANULARITY);
}

/** Whether this value was in the last buffer. */
static bool was_heard (int16_t value) {
    for (int i = 0; i < OUTPUT_GRANULARITY * 2; i++) {
        if (heard[i] == value) return true;
    }
    return false;
}

/** All of an effect, as with 4 MB if `halved`. */
static int16_t *play_effect (const char *path, bool halved, int *count) {
    has_files = true;
    expanded = !halved;
    sfx_t effect = { 0 };
    sfx_load(&effect, path);
    has_files = false;
    expanded = true;
    assert(effect.samples && effect.halved == halved);

    *count = effect.count;
    int16_t *all = calloc(effect.count + 100, 2 * sizeof(int16_t));
    sfx_voice_t voice = { .sfx = &effect };
    for (int at = 0; voice.sfx; at += 100) mix_voice(&voice, all + (at * 2), 100);
    free(effect.samples);
    return all;
}

/** Without an Expansion Pak the long effects have half of the samples. The difference has to be 40 dB lower than the sound. */
static void test_halved_effect (const char *path) {
    int count, halved_count;
    int16_t *whole = play_effect(path, false, &count), *halved = play_effect(path, true, &halved_count);
    assert(count - halved_count == count % 2);
    double sound = 0, difference = 0;
    for (int i = 0; i < halved_count * 2; i++) {
        double d = whole[i] - halved[i];
        sound += (double)whole[i] * whole[i];
        difference += d * d;
    }
    assert(sound > 0 && difference < sound / 10000);
    free(whole);
    free(halved);
}

int main (void) {
    test_halved_effect("assets/sounds/cursorsound.wav");
    test_halved_effect("assets/sounds/error.wav");

    sound_init();

    // A song with a full ring
    plays = true;
    for (int i = 0; i < 40; i++) sound_poll();
    for (int i = 0; i < 5; i++) { hear(); assert(was_heard(1000)); sound_poll(); }

    // It ends by itself while the menu is busy.
    plays = false;
    sound_poll();
    for (int i = 0; i < 100; i++) { sound_poll(); hear(); }
    assert(!was_heard(1000));
    assert(sound_get_underruns() == 0);

    // The next one is left, and almost nothing of the fade is there when the third comes.
    plays = true;
    for (int i = 0; i < 40; i++) sound_poll();
    sound_music_fade_out();
    while (ring_write - ring_read > OUTPUT_GRANULARITY) hear();
    mixed = 2000;
    int waited = 0;
    sound_poll();
    for (hear(); !was_heard(2000); hear()) {
        assert(waited++ < 100);
        sound_poll();
    }
    // One picture that is late by 100 ms
    for (int i = 0; i < 7; i++) { hear(); assert(was_heard(2000)); }
    assert(sound_get_underruns() == 0);

    // Leaving a song that was never heard keeps the end of the one before it.
    for (int i = 0; i < 40; i++) sound_poll();
    sound_music_fade_out();
    while (ring_write - ring_read > 3000) hear();
    uint32_t end = ring_write;
    mixed = 3000;
    sound_poll();
    assert(ring_write != end);
    sound_music_fade_out();
    assert(ring_write == end);
    while (ring_read != ring_write) hear();
    assert(!was_heard(3000));

    // A real gap still counts.
    mixed = 4000;
    for (int i = 0; i < 40; i++) sound_poll();
    for (int i = 0; i < 100; i++) hear();
    assert(sound_get_underruns() == 1);

    sound_deinit();
    return 0;
}
