/**
 * @file heartbeat.h
 * @brief Signs of life in the memory of the SC64, which a PC can read while the menu runs
 * @ingroup menu
 */

#ifndef HEARTBEAT_H__
#define HEARTBEAT_H__

#if defined(FEATURE_PERF_TRACE) || defined(FEATURE_HEARTBEAT)

/** Call once per main loop. The interrupt of the picture writes the numbers, so they go on if the loop stops. */
void heartbeat_poll (int mode);

#else
#define heartbeat_poll(mode)    ((void)0)
#endif

#endif /* HEARTBEAT_H__ */
