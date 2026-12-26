#include <assert.h>
#include <stdio.h>

#include "utils/config_names.c"

int main (void) {
    assert(!config_names_is_missing("sd:/N64/A.ini"));

    int number = config_names_start("sd:/N64");
    config_names_add(number, "Zelda (USA).z64");
    config_names_add(number, "Zelda (USA).ini");
    config_names_add(number, "Mario.INI.tmp");
    // Until the folder is complete, nobody knows.
    assert(!config_names_is_missing("sd:/N64/A.ini"));
    config_names_finish(number);
    assert(config_names_is_missing("sd:/N64/A.ini"));
    assert(!config_names_is_missing("sd:/N64/zelda (usa).ini"));
    assert(!config_names_is_missing("sd:/N64/Mario.ini"));
    assert(!config_names_is_missing("sd:/N64/Sub/A.ini") && !config_names_is_missing("sd:/A.ini") && !config_names_is_missing("sd:/N6/A.ini"));

    config_names_written("sd:/N64/A.ini");
    config_names_written("sd:/Other/B.ini");
    assert(!config_names_is_missing("sd:/N64/A.ini") && config_names_is_missing("sd:/N64/B.ini"));

    number = config_names_start("sd:/");
    config_names_finish(number);
    assert(config_names_is_missing("sd:/A.ini") && !config_names_is_missing("sd:/N64/B.ini"));

    // Too many to remember
    number = config_names_start("sd:/N64");
    for (int i = 0; i < 300; i++) {
        char name[16];
        snprintf(name, sizeof(name), "%d.ini", i);
        config_names_add(number, name);
    }
    config_names_finish(number);
    assert(!config_names_is_missing("sd:/N64/A.ini"));
    // A file came over USB while a folder is read, and after that
    number = config_names_start("sd:/games");
    config_names_forget();
    config_names_add(number, "a.ini");
    config_names_finish(number);
    assert(!config_names_is_current(number) && !config_names_is_known("sd:/games/a.z64"));
    config_names_finish(config_names_start("sd:/games"));
    assert(config_names_is_missing("sd:/games/a.ini"));
    config_names_forget();
    assert(!config_names_is_missing("sd:/games/a.ini"));
    return 0;
}
