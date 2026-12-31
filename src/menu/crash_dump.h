/**
 * @file crash_dump.h
 * @brief After a crash, a copy of the memory in the SC64 that a PC can read, built only with FEATURE_CRASH_DUMP
 * @ingroup menu
 */

#ifndef CRASH_DUMP_H__
#define CRASH_DUMP_H__

#ifdef FEATURE_CRASH_DUMP

/** Call it when the flashcart is known. The crash screen still appears. */
void crash_dump_init (void);

#else
#define crash_dump_init()   ((void)0)
#endif

#endif /* CRASH_DUMP_H__ */
