#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool thread_safe;
    void *(*open) (char *name, int flags);
    int (*lseek) (void *file, int offset, int from);
    int (*read) (void *file, uint8_t *out, int length);
    int (*close) (void *file);
} filesystem_t;
int attach_filesystem (const char *prefix, filesystem_t *filesystem);
