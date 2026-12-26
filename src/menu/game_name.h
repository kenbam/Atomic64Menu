/**
 * @file game_name.h
 * @brief What to call a game on the screen
 * @ingroup menu
 */

#ifndef GAME_NAME_H__
#define GAME_NAME_H__

#include <stddef.h>

#define GAME_NAME_LENGTH    (96)
#define GAME_VERSION_LENGTH (48)

/**
 * @brief Title of a game that is not in the library, from its file name.
 *
 * "Legend of Zelda, The - Ocarina of Time (USA).z64" becomes "The Legend of Zelda - Ocarina of Time".
 */
void game_name_from_file (const char *file_name, char *out, size_t size);

/**
 * @brief What tells this file from other versions of the game, like "Japan, Rev 1".
 *
 * Empty for an American game without a revision. Languages and dump marks are left out.
 */
void game_name_get_version (const char *file_name, char *out, size_t size);

#endif /* GAME_NAME_H__ */
