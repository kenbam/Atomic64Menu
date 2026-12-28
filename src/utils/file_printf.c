/**
 * @file file_printf.c
 * @brief printf to a file with the code of snprintf
 * @ingroup utils
 *
 * Newlib has all of printf twice, once for files and once for memory. These two functions replace the one for files, which saves 12 KB.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "file_printf.h"

/** Up to this it needs no memory from the heap. */
#define SHORT_TEXT      (256)

#ifdef _NEWLIB_VERSION
#define ERROR_FLAG      (__SERR)
#else
#define ERROR_FLAG      (_IO_ERR_SEEN)      // The tests on a PC with glibc
#endif

int file_vprintf (FILE *f, const char *format, va_list arguments) {
    char text[SHORT_TEXT], *all = text;
    va_list again;
    va_copy(again, arguments);
    int length = vsnprintf(text, sizeof(text), format, arguments);
    if (length >= (int) (sizeof(text))) {
        all = malloc((size_t) (length) + 1);
        length = all ? vsnprintf(all, (size_t) (length) + 1, format, again) : -1;
    }
    va_end(again);
    if (length > 0 && fwrite(all, 1, length, f) != (size_t) (length)) {
        length = -1;
    }
    if (all != text) {
        free(all);
    }
    if (length < 0) {
        f->_flags |= ERROR_FLAG;    // safe_file.c looks at ferror and keeps the old file
    }
    return length;
}

#ifdef _NEWLIB_VERSION
int _vfprintf_r (struct _reent *reent, FILE *f, const char *format, va_list arguments) {
    (void) reent;
    return file_vprintf(f, format, arguments);
}

int vfprintf (FILE *f, const char *format, va_list arguments) {
    return file_vprintf(f, format, arguments);
}
#endif
