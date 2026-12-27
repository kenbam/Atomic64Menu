/**
 * @file rdp_trace.c
 * @brief Writes all commands of large frames to the log, for tools/emulator/rdp_cost.py. Only with RDP_CHECK=1 and
 *        -DRDP_TRACE=400000, the pixels of all rectangles in a large frame.
 * @ingroup menu
 */

#ifdef RDP_TRACE

#include <libdragon.h>

#include "rdp_trace.h"

#define WORDS_MAX       (24 * 1024)     // Of 8 bytes
#define TEXTURE_RECTANGLE   (0x24)
#define FILL_RECTANGLE  (0x36)
#define SYNC_FULL       (0x29)

static uint64_t words[WORDS_MAX];
static volatile int used = 0, pixels = 0;
static volatile bool is_started = false, is_done = false;
static bool too_long = false;

static void record (void *context, uint64_t *command, int size) {
    int kind = (command[0] >> 56) & 0x3F;
    if (is_done || !is_started) {
        is_started = is_started || kind == SYNC_FULL;       // Not in the middle of a frame
        return;
    }
    if (used + size > WORDS_MAX) {
        too_long = true;
    } else {
        for (int i = 0; i < size; i++) {
            words[used + i] = command[i];
        }
        used += size;
    }
    if (kind == TEXTURE_RECTANGLE || kind == FILL_RECTANGLE) {
        int x1 = (command[0] >> 46) & 0x3FF, y1 = (command[0] >> 34) & 0x3FF, x0 = (command[0] >> 14) & 0x3FF, y0 = (command[0] >> 2) & 0x3FF;
        pixels += (x1 - x0) * (y1 - y0);
    }
    is_done = kind == SYNC_FULL;
}

void rdp_trace_init (void) {
    rdpq_debug_install_hook(record, NULL);
}

void rdp_trace_poll (void) {
    if (!is_done) {
        return;
    }
    if (pixels >= RDP_TRACE) {
        debugf("RDPTRACE begin %d%s\n", used, too_long ? " cut" : "");
        for (int i = 0; i < used; i += 4) {
            debugf("RDPTRACE %016llx%016llx%016llx%016llx\n", words[i], i + 1 < used ? words[i + 1] : 0, i + 2 < used ? words[i + 2] : 0, i + 3 < used ? words[i + 3] : 0);
        }
        debugf("RDPTRACE end\n");
    }
    too_long = false;
    used = pixels = 0;
    is_started = false;
    is_done = false;
}

#endif
