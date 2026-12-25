/**
 * @file perf_trace.h
 * @brief Heap trace for automated soak tests, built only with FEATURE_PERF_TRACE
 * @ingroup menu
 */

#ifndef PERF_TRACE_H__
#define PERF_TRACE_H__

#ifdef FEATURE_PERF_TRACE

/** Log heap use to the IS-Viewer every few seconds. Call once per main loop. */
void perf_trace_poll(void);

#else
#define perf_trace_poll()   ((void)0)
#endif

#endif /* PERF_TRACE_H__ */
