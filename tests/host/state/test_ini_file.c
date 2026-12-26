#include <sys/stat.h>

#include "host.h"
#include "utils/config_names.h"
#include "utils/ini_file.h"
#include "utils/safe_file.h"

static void expect (mini_t *ini, const char *group, const char *id, const char *value) {
    const char *actual = mini_get_string(ini, group, id, "(none)");
    if (strcmp(actual, value) != 0) {
        fprintf(stderr, "[%s] %s: %s\n", group ? group : "", id, actual);
        exit(1);
    }
}

int main (void) {
    CHECK(ini_load("missing.ini") == NULL);

    // Lines that crash or are misread by mini.c.
    write_file("a.ini", "root=1\r\nno equals sign\n=no key\n\n[menu]\r\nname=a=b\r\nname=second\nempty=\n[menu\nlast=42");
    mini_t *ini = ini_load("a.ini");
    expect(ini, NULL, "root", "1");
    expect(ini, "menu", "name", "a=b");
    expect(ini, "menu", "empty", "");
    expect(ini, "menu", "last", "42");

    CHECK(ini_save(ini));
    CHECK(file_is("a.ini", "root=1\n\n[menu]\nname=a=b\nempty=\nlast=42\n"));

    // A full card keeps the old file.
    fill_card("a.ini");
    mini_set_int(ini, "menu", "last", 43);
    CHECK(!ini_save(ini));
    CHECK(file_is("a.ini", "root=1\n\n[menu]\nname=a=b\nempty=\nlast=42\n"));

    // Power lost between deleting the old file and renaming the new one.
    power_cut_before_rename = true;
    CHECK(!ini_save(ini));
    CHECK(read_file("a.ini") == NULL);
    mini_free(ini);
    power_cut_before_rename = false;
    ini = ini_load("a.ini");
    expect(ini, "menu", "last", "43");
    mini_free(ini);

    // An older leftover never replaces a good file.
    write_file("a.ini", "[menu]\nlast=44\n");
    write_file("a.ini.tmp", "[menu]\nlast=1\n");
    ini = ini_load("a.ini");
    expect(ini, "menu", "last", "44");
    mini_free(ini);

    safe_file_remove("a.ini");
    CHECK(ini_load("a.ini") == NULL);

    write_file("empty.ini", "");
    ini = ini_load("empty.ini");
    CHECK(ini);
    expect(ini, "menu", "last", "(none)");
    mini_free(ini);
    // Saving tells the browser that the game has settings now, no matter who saves.
    CHECK(mkdir("games", 0777) == 0);
    int number = config_names_start("games");
    config_names_finish(number);
    CHECK(config_names_is_missing("games/new.ini"));
    ini = mini_create("games/new.ini");
    mini_set_string(ini, NULL, "cheats_enabled", "1");
    CHECK(ini_save(ini) && !config_names_is_missing("games/new.ini"));
    mini_free(ini);
    return 0;
}
