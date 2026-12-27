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

/** Many values, some of them twice: the first one counts, in the order of the file, as if they were set one by one. */
static void test_many_values (void) {
    static const char *const groups[] = { "", "[a]\n", "[b]\n", "[a]\n" };
    for (int round = 0; round < 50; round++) {
        mini_t *expected = mini_create("many.ini");
        FILE *file = fopen("many.ini", "w");
        for (int g = 0; g < 4; g++) {
            fputs(groups[g], file);
            const char *group = g == 0 ? NULL : g == 2 ? "b" : "a";
            for (int i = rand() % 100; i > 0; i--) {
                char id[16], value[16];
                snprintf(id, sizeof(id), "codes_%d", rand() % 80);
                snprintf(value, sizeof(value), "%d", rand() % 1000);
                fprintf(file, "%s=%s\n", id, value);
                if (mini_value_exists(expected, group, id) != MINI_OK) {
                    mini_set_string(expected, group, id, value);
                }
            }
        }
        fclose(file);
        mini_t *ini = ini_load("many.ini");
        CHECK(ini);
        mini_group_t *a = ini->head, *b = expected->head;
        for (; a && b; a = a->next, b = b->next) {
            CHECK(!a->id == !b->id && (!a->id || strcmp(a->id, b->id) == 0));
            mini_value_t *x = a->head, *y = b->head;
            for (; x && y; x = x->next, y = y->next) {
                CHECK(strcmp(x->id, y->id) == 0 && strcmp(x->val, y->val) == 0 && (x->next || x == a->tail) && (!x->next || x->next->prev == x));
            }
            CHECK(!x && !y);
        }
        CHECK(!a && !b);
        mini_free(ini);
        mini_free(expected);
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
    test_many_values();
    return 0;
}
