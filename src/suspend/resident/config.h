/**
 * @file config.h
 * @brief What the menu tells the code that stays with a game
 * @ingroup suspend
 */

#ifndef SUSPEND_CONFIG_H__
#define SUSPEND_CONFIG_H__

#include <stdint.h>

/** @brief Whether the panel has Suspend. */
typedef enum {
    SUSPEND_NOT,
    SUSPEND_TESTED,
    SUSPEND_EXPERIMENTAL,       /**< The game never went on after a power off on a console, as far as anybody knows */
} suspend_support_t;

/** @brief At PANEL_CONFIG_OFFSET. */
typedef struct {
    uint32_t tv_type;           /**< Of the console. The game may have been started with another one. */
    uint32_t can_suspend;       /**< A suspend_support_t */
    uint32_t save_address;      /**< In the cartridge */
    uint32_t save_size;
    uint32_t has_place;         /**< Suspending replaces a place that the player hasn't used */
    uint32_t is_emulator;
} suspend_config_t;

extern const volatile suspend_config_t config;

#endif // SUSPEND_CONFIG_H__
