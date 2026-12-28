/**
 * @file sound_queue.h
 * @brief Keeps the sound of the game as far ahead as it was
 * @ingroup suspend
 *
 * The sound chip plays on while the game stands still, and runs out. Some games never get ahead again after that, and have
 * a gap in each picture. Only in this file, because the panel and state.c are separate programs.
 */

#ifndef SUSPEND_SOUND_QUEUE_H__
#define SUSPEND_SOUND_QUEUE_H__

#include "hardware.h"

#define MI_INTERRUPTS_PENDING   ((io32_t *) (0x04300008))
#define MI_INTERRUPT_AI         (1 << 2)
#define SILENCE_SEARCH_START    (0x400)
#define SOUND_TIMEOUT_MS        (100)           // More than the longest buffer
#define SOUND_SKIP_SIZE         (0x2000)        // The chip skips this much if a buffer ends at a multiple of it

/** @brief The two buffers that the chip can hold, in bytes. The second one is 0 if there is only one. */
typedef struct {
    uint32_t size[2];
    uint32_t interrupt;         /**< Not 0: the game hasn't seen it yet */
} sound_queue_t;

/** @brief Waits for the second buffer, because only the length of the first one can be read. */
static inline sound_queue_t sound_queue_get (void) {
    sound_queue_t queue = { .interrupt = cpu_io_read(MI_INTERRUPTS_PENDING) & MI_INTERRUPT_AI };
    bool has_two = cpu_io_read(&AI->SR) & AI_SR_FIFO_FULL;
    queue.size[0] = cpu_io_read(&AI->LEN);
    if (has_two) {
        uint32_t start = ticks();
        while ((cpu_io_read(&AI->SR) & AI_SR_FIFO_FULL) && !timed_out(start, SOUND_TIMEOUT_MS));
        queue.size[1] = cpu_io_read(&AI->LEN);
    }
    return queue;
}

/** @brief Finds so many bytes of 0 in the memory of the game. Returns 0 if there are none. */
static inline uint32_t silence_find (uint32_t size, uint32_t search_end) {
    uint32_t found = 0;
    for (uint32_t end = SILENCE_SEARCH_START; end < search_end;) {
        found += 8;
        for (int i = 0; i < 2; i++, end += sizeof(uint32_t)) {
            found = cpu_io_read((io32_t *) (end)) ? 0 : found;
        }
        if ((found >= size) && (end % SOUND_SKIP_SIZE)) {
            return end - size;
        }
    }
    return 0;
}

static inline void silence_play (uint32_t address, uint32_t size) {
    cpu_io_write(&AI->MADDR, address);
    cpu_io_write(&AI->LEN, size);
}

/** @brief Fills the queue with silence again if it ran out meanwhile. */
static inline void sound_queue_put_back (const sound_queue_t *queue, uint32_t search_end) {
    if (cpu_io_read(&AI->SR) & AI_SR_DMA_BUSY) {
        return;
    }
    // Only searched once. The first buffer can be over before a second search is.
    uint32_t largest = (queue->size[0] > queue->size[1]) ? queue->size[0] : queue->size[1];
    uint32_t silence = largest ? silence_find(largest, search_end) : 0;
    for (int i = 0; silence && (i < 2); i++) {
        if (queue->size[i]) {
            silence_play(silence + largest - queue->size[i], queue->size[i]);
        }
    }
    // Without silence the game needs it, to play on
    if (silence && !queue->interrupt) {
        cpu_io_write(&AI->SR, 0);
    }
}

#endif // SUSPEND_SOUND_QUEUE_H__
