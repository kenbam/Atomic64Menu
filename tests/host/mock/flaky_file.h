/** Include it before the code under test. Every fail_every-th read fails, and so do all others until the file is opened again. */
#pragma once

#include <stdio.h>

static int fail_every = 0;
static int read_count = 0;
static FILE *broken_file = NULL;

static FILE *flaky_fopen (const char *path, const char *mode) {
    broken_file = NULL;
    return fopen(path, mode);
}

static size_t flaky_fread (void *data, size_t size, size_t count, FILE *file) {
    if (fail_every > 0 && ++read_count % fail_every == 0) {
        broken_file = file;
    }
    return file == broken_file ? 0 : fread(data, size, count, file);
}

#define fopen flaky_fopen
#define fread flaky_fread
