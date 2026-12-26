/** For test_text_order.py: prints what the menu finds for a game on each card given.
    Arguments: game code, check code, and the folders of the cards. One line for each: name|hook of the page|name|hook of game_text_read() */
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "libdragon.h"
#include "menu/game_texts.h"
#include "menu/rom_metadata.h"

bool directory_exists (char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static void print_card (const char *code, uint64_t check_code) {
    static rom_info_t rom_info;
    memcpy(rom_info.game_code, code, sizeof(rom_info.game_code));
    rom_info.check_code = check_code;
    path_t *path = path_create("X:/a.z64");
    rom_metadata_load(path, &rom_info, true);
    path_free(path);

    char ini[256];
    char hook[64];
    char name[64] = "";
    if (game_text_read("X:/", code, check_code, "metadata.ini", ini, sizeof(ini))) {
        sscanf(ini, "[meta]\nname = %63s", name);
    }
    game_text_read("X:/", code, check_code, "hook.txt", hook, sizeof(hook));
    printf("%s|%s|%s|%s\n", rom_info.metadata.name, rom_info.metadata.hook, name, hook);
}

int main (int argc, char **argv) {
    for (int i = 3; i < argc; i++) {
        fflush(stdout);
        // The pack is only read once in a process.
        pid_t child = fork();
        if (child == 0) {
            if (chdir(argv[i]) != 0) {
                exit(1);
            }
            print_card(argv[1], strtoull(argv[2], NULL, 16));
            exit(0);
        }
        int status;
        if (waitpid(child, &status, 0) != child || status != 0) {
            return 1;
        }
    }
    return 0;
}
