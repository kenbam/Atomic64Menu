// The little of libdragon that joypad_accessory.c uses besides the Joybus.
#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#define assertf(condition, ...) assert(condition)

typedef struct timer_link { void (*callback) (int ovfl, void *ctx); void *ctx; bool running; } timer_link_t;
#define TIMER_TICKS(us)     (us)
#define TF_ONE_SHOT         0
#define TF_DISABLED         0
timer_link_t *new_timer_context (int ticks, int flags, void (*callback) (int ovfl, void *ctx), void *ctx);
void restart_timer (timer_link_t *timer);
void stop_timer (timer_link_t *timer);

static inline void disable_interrupts (void) {}
static inline void enable_interrupts (void) {}
static inline void register_RESET_handler (void (*callback) (void)) {}
static inline void unregister_RESET_handler (void (*callback) (void)) {}
uint32_t exception_reset_time (void);
static inline bool sys_bbplayer (void) { return false; }

typedef int kirq_wait_t;
#define __kernel            false
static inline kirq_wait_t kirq_begin_wait_si (void) { return 0; }
static inline void kirq_wait (kirq_wait_t *wait) {}
