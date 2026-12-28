/**
 * @file file_printf.h
 * @brief printf to a file with the code of snprintf
 * @ingroup utils
 */

#ifndef FILE_PRINTF_H__
#define FILE_PRINTF_H__

#include <stdarg.h>
#include <stdio.h>

/** @brief What vfprintf, fprintf and printf call. Returns the length, or -1 with the error of the file set. Writes all of the text or none if there is no memory. */
int file_vprintf (FILE *f, const char *format, va_list arguments);

#endif
