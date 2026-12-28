// Just enough of libdragon for flashcart_utils.c.
#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FMT_RGBA16 0
typedef struct { void *buffer; } surface_t;

static inline void data_cache_hit_writeback_invalidate (void *p, size_t n) {}
#define debugf(...) ((void) 0)
static inline void data_cache_hit_writeback (void *p, size_t n) {}
static inline void dma_read_async (void *ram, uint32_t pi, size_t n) {}
static inline void dma_write_raw_async (void *ram, uint32_t pi, size_t n) {}
static inline void dma_wait (void) {}
static inline void io_write (uint32_t pi, uint32_t value) {}
static inline void wait_ms (unsigned long ms) {}
