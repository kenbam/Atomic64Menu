// The paths of save files. The first player's must never change, or the saves on every card are gone.
#include "host.h"
#include "menu/save_path.h"

static void check (const char *game, const char *extension, bool use_saves_folder, const char *expected) {
    path_t *game_path = path_create(game);
    path_t *path = save_path_create(game_path, extension, use_saves_folder);
    if (strcmp(path_get(path), expected) != 0) {
        fprintf(stderr, "%s has its save at %s\n", game, path_get(path));
    }
    CHECK(strcmp(path_get(path), expected) == 0);
    path_free(path);
    path_free(game_path);
}

int main (void) {
    check("sd:/N64/Game (USA).z64", "sav", true, "sd:/N64/saves/Game (USA).sav");
    check("sd:/N64/Game (USA).z64", "sav", false, "sd:/N64/Game (USA).sav");
    check("sd:/Game.z64", "sav", true, "sd:/saves/Game.sav");
    check("sd:/Game.z64", "sav", false, "sd:/Game.sav");
    check("sd:/N64/Game.z64", "Master Quest.sav", true, "sd:/N64/saves/Game.Master Quest.sav");
    check("sd:/NES/Game v1.1.nes", "sav", true, "sd:/NES/saves/Game v1.1.sav");
    check("sd:/NES/No extension", "sav", true, "sd:/NES/saves/No extension.sav");

    path_t *game = path_create("card/N64/Game.z64");
    path_t *save = save_path_create(game, "sav", true);
    CHECK(save_path_create_folder(save, game));
    write_file(path_get(save), "save");
    path_free(save);
    path_free(game);
}
