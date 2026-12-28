/**
 * @file auto_game.h
 * @brief What the panel and state.c tell the test. Nothing without PANEL_AUTO.
 * @ingroup suspend
 */

#ifndef SUSPEND_AUTO_GAME_H__
#define SUSPEND_AUTO_GAME_H__

#ifdef PANEL_AUTO

#include "suspend/auto/auto.h"

#define auto_ram                ((auto_ram_t *) (AUTO_RAM_ADDRESS))
/** @brief Only in a game that the plan started. */
#define AUTO(call)              do { if (auto_ram->magic == AUTO_RAM_MAGIC) { auto_ram->call; } } while (0)
#define AUTO_NOTE(what, a, b, writable)     auto_note(what, a, b, writable)

/** One function, because there is little room. */
__attribute__((noinline, unused)) static void auto_note (uint32_t what, uint32_t a, uint32_t b, uint32_t writable) {
    AUTO(note(what, a, b, writable));
}

/** @brief Remembers how far something got, for the next note. */
#define AUTO_REACHED(place)     (auto_reached = (place))

#else

#define AUTO_NOTE(what, a, b, writable)     do {} while (0)
#define AUTO_REACHED(place)     do {} while (0)

#endif

#endif // SUSPEND_AUTO_GAME_H__
