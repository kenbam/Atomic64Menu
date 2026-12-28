#include <assert.h>
#include <errno.h>
#include <sys/stat.h>
#include "host.h"
#include "menu/folder_list.h"
#include "utils/config_names.h"
#include "utils/fs.h"

static uint64_t now = 0;
static int allowed = 1 << 30;      // Allocations until there is no memory
static settings_t settings;

void *__real_malloc (size_t size);
void *__real_realloc (void *data, size_t size);
void *__wrap_malloc (size_t size) {
    return allowed-- > 0 ? __real_malloc(size) : NULL;
}
void *__wrap_realloc (void *data, size_t size) {
    return allowed-- > 0 ? __real_realloc(data, size) : NULL;
}

static int files_until_error = 1 << 30;
directory_result_t __real_directory_next (directory_t *directory);
directory_result_t __wrap_directory_next (directory_t *directory) {
    return files_until_error-- > 0 ? __real_directory_next(directory) : DIRECTORY_ERROR;
}

uint64_t get_ticks_us (void) {
    return now += 1000;
}

static void create (const char *path) {
    fclose(fopen(path, "w"));
}

/** Returns how many files there are, and checks the types. */
static int read_all (const char *path) {
    entry_t *list = NULL;
    name_block_t *names = NULL;
    int32_t count = 0;
    assert(folder_list_read(path, &settings, &list, &names, &count));
    for (int i = 0; i < count; i++) {
        assert(list[i].index == i && !list[i].path);
        assert(list[i].type == (strstr(list[i].name, ".z64") ? ENTRY_TYPE_ROM : strstr(list[i].name, "saves") || strstr(list[i].name, "menu")
            ? ENTRY_TYPE_DIR : ENTRY_TYPE_OTHER));
    }
    free(list);
    name_blocks_free(&names);
    return count;
}

static int by_name (const void *a, const void *b) {
    return strcmp(((const entry_t *)a)->name, ((const entry_t *)b)->name);
}

/** Files are renamed and deleted while the list is open, and it is sorted. */
static void check_changes (void) {
    mkdir("sd:/changes", 0777);
    create("sd:/changes/c.z64");
    assert(read_all("sd:/changes") == 1);
    create("sd:/changes/a.z64");
    create("sd:/changes/b.z64");
    entry_t *list = NULL;
    name_block_t *names = NULL;
    int32_t count = 0;
    assert(folder_list_read("sd:/changes", &settings, &list, &names, &count) && count == 3);
    remove("sd:/changes/a.z64");
    rename("sd:/changes/b.z64", "sd:/changes/d.z64");
    assert(read_all("sd:/changes") == 2);
    qsort(list, count, sizeof(*list), by_name);
    assert(!strcmp(list[0].name, "a.z64") && !strcmp(list[1].name, "b.z64") && !strcmp(list[2].name, "c.z64"));
    free(list);
    name_blocks_free(&names);
}

/** Thousands of files with long names, and no memory at every point of reading them. */
static void check_many (void) {
    mkdir("sd:/many", 0777);
    char path[300];
    for (int i = 0; i < 5000; i++) {
        snprintf(path, sizeof(path), "sd:/many/%0*d.z64", i % 2 ? 251 : 8, i);
        create(path);
    }
    int start = allowed;
    assert(read_all("sd:/many") == 5000);
    int needed = start - allowed;
    assert(needed > 100 && needed < 400);
    for (int i = 0; i < needed; i++) {
        entry_t *list = NULL;
        name_block_t *names = NULL;
        int32_t count = 0;
        allowed = i;
        bool ok = folder_list_read("sd:/many", &settings, &list, &names, &count);
        allowed = 1 << 30;
        assert(ok || (!list && !names && count == 0));
        assert(folder_list_had_no_memory() == !ok);
        free(list);
        name_blocks_free(&names);
    }
    assert(read_all("sd:/many") == 5000);
}

/** Games for the Genesis emulator are found by their name. A .bin file is anything, so it stays as it is. */
static void check_genesis_types (void) {
    static const struct { const char *name; entry_type_t type; } files[] = {
        { "a.md", ENTRY_TYPE_EMULATOR }, { "b.GEN", ENTRY_TYPE_EMULATOR }, { "c.smd", ENTRY_TYPE_EMULATOR },
        { "d.bin", ENTRY_TYPE_OTHER }, { "e.mdx", ENTRY_TYPE_OTHER },
    };
    mkdir("sd:/genesis", 0777);
    char path[64];
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        snprintf(path, sizeof(path), "sd:/genesis/%s", files[i].name);
        create(path);
    }
    entry_t *list = NULL;
    name_block_t *names = NULL;
    int32_t count = 0;
    assert(folder_list_read("sd:/genesis", &settings, &list, &names, &count) && count == 5);
    for (int i = 0; i < count; i++) {
        for (size_t j = 0; j < sizeof(files) / sizeof(files[0]); j++) {
            assert(strcmp(list[i].name, files[j].name) != 0 || list[i].type == files[j].type);
        }
    }
    free(list);
    name_blocks_free(&names);
}

int main (void) {
    mkdir("sd:", 0777);
    mkdir("sd:/menu", 0777);
    mkdir("sd:/games", 0777);
    mkdir("sd:/games/menu", 0777);
    mkdir("sd:/games/saves", 0777);
    mkdir("sd:/empty", 0777);
    check_genesis_types();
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
    folder_list_prepare("sd:/games", &settings, 5000);
    assert(!config_names_is_known("sd:/games/1.z64"));
    assert(read_all("sd:/games") == 54);
    int steps = 1;
    while (!folder_list_prepare("sd:/games", &settings, 5000)) {
        steps++;
    }
    assert(steps > 5 && steps < 50);
    assert(config_names_is_known("sd:/games/1.z64"));
    create("sd:/games/new");
    assert(read_all("sd:/games") == 54);
    assert(read_all("sd:/games") == 55);
    folder_list_prepare("sd:/games", &settings, 5000);
    settings.show_protected_entries = false;
    assert(read_all("sd:/games") == 54);

    // Another folder, and forgetting in the middle
    folder_list_prepare("sd:/games", &settings, 5000);
    assert(read_all("sd:/empty") == 0);
    folder_list_prepare("sd:/games", &settings, 5000);
    folder_list_forget();

    entry_t *list = NULL;
    name_block_t *names = NULL;
    int32_t count = 0;
    assert(folder_list_prepare("sd:/missing", &settings, 5000));
    assert(!folder_list_read("sd:/missing", &settings, &list, &names, &count) && !list && !names && count == 0);
    assert(!folder_list_had_no_memory());
    assert(read_all("sd:/games") == 54);

    // The card fails in the middle, and something else had no memory before that
    files_until_error = 20;
    assert(!folder_list_prepare("sd:/games", &settings, 5000));
    errno = ENOMEM;
    assert(!folder_list_read("sd:/games", &settings, &list, &names, &count) && !folder_list_had_no_memory());
    files_until_error = 1 << 30;

    check_changes();
    check_many();
    return 0;
}
