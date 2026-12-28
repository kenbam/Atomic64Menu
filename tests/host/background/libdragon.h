// The parts of libdragon that touch the bus. test_background.c simulates them.
#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FMT_RGBA16 0
typedef struct { void *buffer; } surface_t;

#define CachedAddr(p)       (p)
#define PhysicalAddr(p)     ((uintptr_t)(p) < 0x20000000 ? (uint32_t)(uintptr_t)(p) : 0)

static inline void data_cache_hit_writeback_invalidate (void *p, size_t n) {}
#define debugf(...) ((void) 0)
static inline void data_cache_hit_writeback (void *p, size_t n) {}
static inline bool is_memory_expanded (void) { return true; }

uint32_t exception_reset_time (void);
int dma_busy (void);
void dma_wait (void);
void dma_read_raw_async (void *ram, uint32_t pi, size_t size);
void dma_read_async (void *ram, uint32_t pi, size_t size);
void dma_write_raw_async (void *ram, uint32_t pi, size_t size);
uint32_t io_read (uint32_t address);
void io_write (uint32_t address, uint32_t value);
static inline void wait_ms (unsigned long ms) {}
