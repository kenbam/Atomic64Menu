/**
 * @file sound_speed.c
 * @brief How fast the game plays its sound
 * @ingroup suspend
 *
 * AI_DACRATE can't be read, but the length of what is left to play goes down with it. The idea is from mon_airate in monitor.S of
 * SC64 Save States by John Steinmeyer, which measures the sound of the game.
 */

#include "hardware.h"
#include "sound_speed.h"

#define MEASURE_MS              (10)
#define MIN_MS                  (2)             // SILENCE_FOR_SPEED takes 2.6 ms at 48 kHz
#define TRIES                   (4)             // The sound of the game can end in the middle
#define SAMPLE_SIZE             (4)


static void play (uint32_t *silence) {
    for (size_t i = 0; i < SILENCE_FOR_SPEED / sizeof(uint32_t); i++) {
        cpu_io_write(&silence[i], 0);
    }
    cpu_io_write(&AI->MADDR, PHYSICAL_ADDRESS(silence));
    cpu_io_write(&AI->LEN, SILENCE_FOR_SPEED);
}

static uint32_t measure (void) {
    uint32_t start = ticks(), first = start, last = start, length = cpu_io_read(&AI->LEN), first_length = 0;
    while (!timed_out(start, MEASURE_MS) && (cpu_io_read(&AI->SR) & AI_SR_DMA_BUSY)) {
        uint32_t left = cpu_io_read(&AI->LEN);
        uint32_t now = ticks();
        if (left == length) {
            continue;
        }
        if (first == start) {
            first = now;
            first_length = left;
        } else if (left > length) {
            break;      // The next buffer
        }
        last = now;
        length = left;
    }
    return ((last - first) >= (MIN_MS * TICKS_PER_MS)) ? ((last - first) * (SAMPLE_SIZE * SOUND_SPEED_ONE) / (first_length - length)) : 0;
}

uint32_t sound_speed_measure (uint32_t *silence) {
    uint32_t speed = 0;
    for (int i = 0; (i < TRIES) && !speed; i++) {
        if (!(cpu_io_read(&AI->SR) & AI_SR_DMA_BUSY)) {
            play(silence);
        }
        speed = measure();
    }
    return speed;
}
