#include <assert.h>
#include <sys/stat.h>
#include "host.h"
#include "menu/folder_list.h"
#include "utils/config_names.h"
#include "utils/fs.h"

static uint64_t now = 0;
static settings_t settings;

uint64_t get_ticks_us (void) {
    return now += 1000;
}

void sound_poll_if_low (void) {
}

char *strip_fs_prefix (char *path) {
    char *found = strstr(path, ":/");
    return found ? found + 1 : path;
}

bool file_has_extensions (char *path, const char *extensions[]) {
    char *extension = strrchr(path, '.');
    for (; extension && *extensions; extensions++) {
        if (strcmp(extension + 1, *extensions) == 0) {
            return true;
        }
    }
    return false;
}

void directory_close (void *cookie) {
    closedir(cookie);
}

static void create (const char *path) {
    fclose(fopen(path, "w"));
}

/** Returns how many files there are, and checks the types. */
static int read_all (const char *path) {
    entry_t *list = NULL;
    int32_t count = 0;
    assert(folder_list_read(path, &settings, &list, &count));
    for (int i = 0; i < count; i++) {
        assert(list[i].index == i && !list[i].path);
        assert(list[i].type == (strstr(list[i].name, ".z64") ? ENTRY_TYPE_ROM : strstr(list[i].name, "saves") || strstr(list[i].name, "menu")
            ? ENTRY_TYPE_DIR : ENTRY_TYPE_OTHER));
        free(list[i].name);
    }
    free(list);
    return count;
}

int main (void) {
    mkdir("sd:", 0777);
    mkdir("sd:/menu", 0777);
    mkdir("sd:/games", 0777);
    mkdir("sd:/games/menu", 0777);
    mkdir("sd:/games/saves", 0777);
    mkdir("sd:/empty", 0777);
    for (int i = 0; i < 50; i++) {
        char path[32];
        snprintf(path, sizeof(path), "sd:/games/%d.z64", i);
        create(path);
    }
    create("sd:/games/1.ini");
    create("sd:/games/1.DATEL.txt");
    create("sd:/games/._1.z64");
    create("sd:/games/Thumbs.db");
    create("sd:/games/other");

    // "menu" is only hidden in the root
    assert(read_all("sd:/games") == 52);
    settings.show_saves_folder = true;
    assert(read_all("sd:/games") == 53);
    settings.show_protected_entries = true;
    assert(read_all("sd:/games") == 54);
    assert(config_names_is_missing("sd:/games/2.ini") && !config_names_is_missing("sd:/games/1.ini"));

    // Opened in the middle, after the end, and after a change of the settings
    folder_list_prepare("sd:/games", &settings);
    assert(!config_names_is_known("sd:/games/1.z64"));
    assert(read_all("sd:/games") == 54);
    for (int i = 0; i < 100; i++) {
        folder_list_prepare("sd:/games", &settings);
    }
    assert(config_names_is_known("sd:/games/1.z64"));
    create("sd:/games/new");
    assert(read_all("sd:/games") == 54);
    assert(read_all("sd:/games") == 55);
    folder_list_prepare("sd:/games", &settings);
    settings.show_protected_entries = false;
    assert(read_all("sd:/games") == 54);

    // Another folder, and forgetting in the middle
    folder_list_prepare("sd:/games", &settings);
    assert(read_all("sd:/empty") == 0);
    folder_list_prepare("sd:/games", &settings);
    folder_list_forget();

    entry_t *list = NULL;
    int32_t count = 0;
    folder_list_prepare("sd:/missing", &settings);
    assert(!folder_list_read("sd:/missing", &settings, &list, &count) && !list && count == 0);
    assert(read_all("sd:/games") == 54);
    return 0;
}
