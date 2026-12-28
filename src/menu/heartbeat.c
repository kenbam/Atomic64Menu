/**
 * @file heartbeat.c
 * @brief Signs of life in the memory of the SC64, which a PC can read while the menu runs
 * @ingroup menu
 */

#if defined(FEATURE_PERF_TRACE) || defined(FEATURE_HEARTBEAT)

#include <libdragon.h>

#include "flashcart/background_load.h"
#include "suspend/resident/layout.h"
#include "flashcart/flashcart.h"
#include "heartbeat.h"
#include "sound.h"

#define HEARTBEAT_ADDRESS   (0x133FF000)    // Right below the cache for the SD card
#define HEARTBEAT_MAGIC     (0x42454154)    // BEAT

_Static_assert(HEARTBEAT_ADDRESS >= BACKGROUND_LOAD_MEMORY_END, "The covers and the next game are in this memory");
_Static_assert(HEARTBEAT_ADDRESS >= STATE_CART_END, "A suspended game waits in this memory when the menu starts");

static volatile uint32_t loops = 0;
static volatile int current_mode = 0;

/** Runs in the interrupt of the picture. */
static void beat (void *arg) {
    static uint32_t fields = 0, next = 0, beats = 0;
    fields++;
    // A transfer of the menu must not be disturbed, so wait for a field without one
    if (fields < next || flashcart_is_memory_reserved() || (*PI_STATUS & (PI_STATUS_DMA_BUSY | PI_STATUS_IO_BUSY))) {
        return;
    }
    next = fields + 60;
    uint32_t data[] = { HEARTBEAT_MAGIC, ++beats, fields, loops, current_mode, sound_get_underruns(), *SP_STATUS, *DP_STATUS };
    for (int i = 0; i < (int)(sizeof(data) / sizeof(data[0])); i++) {
        io_write(HEARTBEAT_ADDRESS + (i * 4), data[i]);
    }
    // A DMA that starts during a write is lost
    while (*PI_STATUS & PI_STATUS_IO_BUSY) {}
}

void heartbeat_poll (int mode) {
    if (loops++ == 0) {
        vi_install_vblank_handler(beat, NULL);
    }
    current_mode = mode;
}

#endif
