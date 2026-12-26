#include <sys/stat.h>
#include "../sound.h"
#include "utils/fs.h"

#include "views.h"

static struct stat st;

static file_info_t info;

static void process (menu_t *menu) {
    if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER;
    }
}

static void draw (menu_t *menu, surface_t *d) {
    rdpq_attach(d, NULL);

    ui_components_background_draw();

    ui_components_layout_draw();

    ui_components_file_info_draw(menu->browser.entry->name, &info);

    ui_components_actions_bar_text_draw(STL_DEFAULT,
        ALIGN_LEFT, VALIGN_TOP,
        "\n"
        "B: Back"
    );

    rdpq_detach_show();
}


void view_file_info_init (menu_t *menu) {
    path_t *path;
    if (menu->browser.entry->path) {
        path = path_create(menu->browser.entry->path);
    } else {
        path = path_clone_push(menu->browser.directory, menu->browser.entry->name);
    }

    if (stat(path_get(path), &st)) {
        menu_show_error(menu, "Couldn't obtain file information");
        info = (file_info_t){0};
    } else {
        info = (file_info_t){
            .directory = S_ISDIR(st.st_mode),
            .writeable = (st.st_mode & S_IWUSR),
            .encrypted = false,
            .mtime = st.st_mtime,
            .size = st.st_size,
            .compressed = false,
            .crc32 = 0,
        };
    }

    path_free(path);
}

void view_file_info_display (menu_t *menu, surface_t *display) {
    process(menu);
    draw(menu, display);
}
