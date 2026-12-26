/**
 * @file config_names.h
 * @brief Which games of the open folder have a settings file
 * @ingroup utils
 *
 * Most games have none, and finding that out takes two searches of a folder with hundreds of files.
 * The browser reads all names anyway, so it leaves the ones of settings files here.
 */

#ifndef CONFIG_NAMES_H__
#define CONFIG_NAMES_H__

#include <stdbool.h>

/** @brief Forget everything, and start with a folder. */
void config_names_start (const char *folder);

/** @brief Add a file of the folder. Names that aren't settings files are ignored. */
void config_names_add (const char *name);

/** @brief All files of the folder were added. */
void config_names_finish (void);

/** @brief Returns true if there is surely no settings file or leftover of one at this path. */
bool config_names_is_missing (const char *ini_path);

/** @brief A settings file was written. */
void config_names_written (const char *ini_path);

#endif /* CONFIG_NAMES_H__ */
