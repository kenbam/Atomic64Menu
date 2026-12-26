/**
 * @file config_names.h
 * @brief Which games of a folder have a settings file
 * @ingroup utils
 *
 * Most games have none, and finding that out takes two searches of a folder with hundreds of files.
 * folder_list.c and read_ahead.c read all names anyway, so they leave the ones of settings files here.
 */

#ifndef CONFIG_NAMES_H__
#define CONFIG_NAMES_H__

#include <stdbool.h>

/** @brief Forget everything, and start with a folder. Returns a number for the calls below, which do nothing after another start. */
int config_names_start (const char *folder);

/** @brief Forget everything, because any file may have been written. */
void config_names_forget (void);

/** @brief Add a file of the folder. Names that aren't settings files are ignored. */
void config_names_add (int number, const char *name);

/** @brief All files of the folder were added. */
void config_names_finish (int number);

/** @brief Returns true if nothing else was started since the start that returned this number. */
bool config_names_is_current (int number);

/** @brief Returns true if all files of the folder of this file were added. */
bool config_names_is_known (const char *file_path);

/** @brief Returns true if there is surely no settings file or leftover of one at this path. */
bool config_names_is_missing (const char *ini_path);

/** @brief A settings file was written. */
void config_names_written (const char *ini_path);

#endif /* CONFIG_NAMES_H__ */
