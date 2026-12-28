/**
 * @file perf_trace.c
 * @brief Heap trace for automated soak tests, built only with FEATURE_PERF_TRACE
 * @ingroup menu
 */

#ifdef FEATURE_PERF_TRACE

#include <malloc.h>
#include <libdragon.h>

#include "canvas.h"
#include "perf_trace.h"
#include "sound.h"
#include "utils/memory.h"
#include "utils/random_seed.h"

#define PERF_TRACE_INTERVAL_MS  (5000)

void perf_trace_poll(void) {
    static uint32_t next_ms = 0;
    static bool ready = false;
    uint32_t now = get_ticks_ms();

    if (!ready) {
        debug_init_isviewer();
        ready = true;
#ifdef RDP_CHECK
        debugf("RDP_CHECK is on\n");
#endif
    }
    if (now < next_ms) {
        return;
    }
    next_ms = now + PERF_TRACE_INTERVAL_MS;

    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    struct mallinfo mi = mallinfo();
    size_t largest = 0;
    for (size_t step = 4 * 1024 * 1024; step >= 256; step /= 2) {
        largest += memory_is_free(largest + step) ? step : 0;
    }
    debugf("HEAP t=%lu total=%d used=%d arena=%d free_chunks=%d top=%d largest=%d background=%d underruns=%lu seed=%lu\n",
        (unsigned long)now, heap.total, heap.used, (int)mi.arena, (int)mi.ordblks, (int)mi.keepcost, (int)largest, canvas_has_background(),
        (unsigned long)sound_get_underruns(), (unsigned long)random_seed_get_first());
    canvas_log_frames();
}

#endif
