/**
 * @file pak_file_name.h
 * @brief What to call a Controller Pak file on the screen
 * @ingroup menu
 */

#ifndef PAK_FILE_NAME_H__
#define PAK_FILE_NAME_H__

#include <stddef.h>
#include <time.h>

/**
 * @brief Split the name of a backup, like "Pak 2026-12-25 22.01 MARIO KART 64 +1.pak".
 *
 * @param title "Mario Kart 64 and 1 more". For other files, the name without its extension.
 * @param when The date and time in it. `tm_mday` is 0 without one.
 */
void pak_file_name_split (const char *file_name, char *title, size_t size, struct tm *when);

#endif /* PAK_FILE_NAME_H__ */
