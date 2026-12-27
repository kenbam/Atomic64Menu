/**
 * @file rdp_trace.h
 * @brief Writes all commands of some frames to the log
 * @ingroup menu
 */

#ifndef RDP_TRACE_H__
#define RDP_TRACE_H__

#ifdef RDP_TRACE

/** @brief Call after rdpq_debug_start(). */
void rdp_trace_init (void);

/** @brief Call once in each frame. */
void rdp_trace_poll (void);

#else
#define rdp_trace_init()    ((void)0)
#define rdp_trace_poll()    ((void)0)
#endif

#endif
