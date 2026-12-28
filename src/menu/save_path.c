/**
 * @file save_path.c
 * @brief Where the save file of a game is
 * @ingroup menu
 */

#include <string.h>

#include "save_path.h"
#include "utils/fs.h"

path_t *save_path_create (path_t *game, const char *extension, bool use_saves_folder, const char *player) {
    path_t *path = path_clone(game);
    path_ext_replace(path, (char *)extension);
    if (use_saves_folder || player[0]) {
        path_push_subdir(path, SAVE_DIRECTORY_NAME);
    }
    if (player[0]) {
        path_push_subdir(path, player);
    }
    return path;
}

bool save_path_is_too_long (path_t *save) {
    const char *name = file_basename(path_get(save));
    return file_name_get_units(name, strlen(name)) + strlen(".bak99") > FILE_NAME_UNITS_MAX;
}

bool save_path_create_folder (path_t *save, path_t *game) {
    path_t *folder = path_clone(save);
    path_t *game_folder = path_clone(game);
    path_pop(folder);
    path_pop(game_folder);
    bool error = strcmp(path_get(folder), path_get(game_folder)) != 0 && directory_create(path_get(folder));
    path_free(game_folder);
    path_free(folder);
    return !error;
}
