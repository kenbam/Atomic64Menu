// The paths of save files. The first player's must never change, or the saves on every card are gone.
#include "host.h"
#include "menu/save_path.h"

static void check_player (const char *player, const char *game, const char *extension, bool use_saves_folder, const char *expected) {
    path_t *game_path = path_create(game);
    path_t *path = save_path_create(game_path, extension, use_saves_folder, player);
    if (strcmp(path_get(path), expected) != 0) {
        fprintf(stderr, "%s has its save at %s\n", game, path_get(path));
    }
    CHECK(strcmp(path_get(path), expected) == 0);
    path_free(path);
    path_free(game_path);
}

static void check (const char *game, const char *extension, bool use_saves_folder, const char *expected) {
    check_player("", game, extension, use_saves_folder, expected);
}

int main (void) {
    check("sd:/N64/Game (USA).z64", "sav", true, "sd:/N64/saves/Game (USA).sav");
    check("sd:/N64/Game (USA).z64", "sav", false, "sd:/N64/Game (USA).sav");
    check("sd:/Game.z64", "sav", true, "sd:/saves/Game.sav");
    check("sd:/Game.z64", "sav", false, "sd:/Game.sav");
    check("sd:/N64/Game.z64", "Master Quest.sav", true, "sd:/N64/saves/Game.Master Quest.sav");
    check("sd:/NES/Game v1.1.nes", "sav", true, "sd:/NES/saves/Game v1.1.sav");
    check("sd:/GB/Game.gb", "gb.atomic", true, "sd:/GB/saves/Game.gb.atomic");
    check("sd:/NES/No extension", "sav", true, "sd:/NES/saves/No extension.sav");

    // Another player's never depend on the setting.
    for (int folder = 0; folder < 2; folder++) {
        check_player("Alice - player K3F9Z", "sd:/N64/Game.z64", "sav", folder, "sd:/N64/saves/Alice - player K3F9Z/Game.sav");
        check_player("Alice - player K3F9Z", "sd:/Game.z64", "Mod.sav", folder, "sd:/saves/Alice - player K3F9Z/Game.Mod.sav");
    }

    path_t *game = path_create("card/N64/Game.z64");
    path_t *save = save_path_create(game, "sav", false, "Alice - player K3F9Z");
    CHECK(save_path_create_folder(save, game));
    write_file(path_get(save), "save");
    path_free(save);
    path_free(game);
}
