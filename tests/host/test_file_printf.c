// printf to a file has to write the same as the one of the C library, and set the length.
#include <assert.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool no_memory;

static void *get_memory (size_t size) {
    return no_memory ? NULL : malloc(size);
}

#define malloc get_memory
#include "utils/file_printf.c"
#undef malloc

__attribute__((format(printf, 2, 3))) static int print (FILE *f, const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    int length = file_vprintf(f, format, arguments);
    va_end(arguments);
    return length;
}

#define CHECK(...) do { \
    char wanted[5000], data[5000]; \
    int wanted_length = snprintf(wanted, sizeof(wanted), __VA_ARGS__); \
    FILE *f = tmpfile(); \
    assert(f && print(f, __VA_ARGS__) == wanted_length && !ferror(f)); \
    rewind(f); \
    assert(fread(data, 1, sizeof(data), f) == (size_t) wanted_length && memcmp(data, wanted, wanted_length) == 0); \
    fclose(f); \
} while (0)

int main (void) {
    char text[4000];
    memset(text, 'x', sizeof(text));
    for (int length = 0; length < (int) sizeof(text); length += (length < 250 || length > 260) ? 50 : 1) {
        CHECK("%.*s", length, text);
        CHECK("%d_path=%.*s\n", 12, length, text);
    }
    CHECK("tracker=%08" PRIx32 " %" PRIu32 " %" PRId64 " %5.2f %c%%\n", UINT32_C(0xABC), UINT32_MAX, INT64_MIN, -1.255, 'a');
    CHECK("%.*s %" PRId64 " %s %f\n", 300, text, INT64_MAX, "end", 0.5);      // The arguments are read twice

    FILE *f = tmpfile();
    no_memory = true;
    assert(print(f, "%.*s", 255, text) == 255);
    assert(print(f, "%.*s", 256, text) == -1);
    assert(ferror(f) && ftell(f) == 255);       // All of a line or nothing
    assert(print(f, "short") == 5 && ferror(f));
    fclose(f);

    f = fopen("/dev/null", "r");    // Can't be written
    assert(f && print(f, "a") == -1 && ferror(f));
    fclose(f);
}
