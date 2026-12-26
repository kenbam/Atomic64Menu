#pragma once
#include <stdint.h>
#include <stdlib.h>

typedef enum { FMT_RGBA16 } tex_format_t;
typedef struct {
    uint16_t width, height, stride;
    void *buffer;
} surface_t;

static inline surface_t surface_alloc(tex_format_t format, uint16_t width, uint16_t height) {
    (void)format;
    uint16_t stride = (width * 2 + 7) & ~7;
    return (surface_t) { width, height, stride, malloc(height * stride) };
}

static inline void surface_free(surface_t *surface) {
    free(surface->buffer);
    surface->buffer = NULL;
}
