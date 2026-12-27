/**
 * @file config.h
 * @brief What the menu tells the code that stays with a game
 * @ingroup suspend
 */

#ifndef SUSPEND_CONFIG_H__
#define SUSPEND_CONFIG_H__

#include <stdint.h>

/** @brief At PANEL_CONFIG_OFFSET. */
typedef struct {
    uint32_t tv_type;           /**< Of the console. The game may have been started with another one. */
    uint32_t can_suspend;       /**< There is room for a state behind the game */
    uint32_t save_address;      /**< In the cartridge */
    uint32_t save_size;
    uint32_t has_place;         /**< Suspending replaces a place that the player hasn't used */
} suspend_config_t;

extern const volatile suspend_config_t config;

#endif // SUSPEND_CONFIG_H__
