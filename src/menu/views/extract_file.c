#include <miniz.h>
#include <miniz_zip.h>
#include <sys/utime.h>
#include "../disk_library.h"
#include "../browser_grid.h"
#include "../game_check.h"
#include "../library_check.h"
#include "../sound.h"

#include "utils/fs.h"
#include "utils/safe_file.h"
#include "views.h"

static mz_zip_archive_file_stat st;

static size_t mz_zip_file_write_callback(void *pOpaque, mz_uint64 ofs, const void *pBuf, size_t n) {
    float progress = ofs / (float)st.m_uncomp_size;
    surface_t *d = (progress >= 1.0f) ? canvas_get_display() : canvas_try_get_display();
    n = fwrite(pBuf, 1, n, (FILE *)pOpaque);
    sound_poll_if_low();

    if (d) {
        canvas_begin(d);

        ui_components_background_draw();

        ui_components_loader_draw(progress, "Extracting...");  

        canvas_show();
    }

    return n;
}

static void extract(menu_t *menu) {
    path_t *path = path_clone(menu->browser.directory);
    path_pop(path);
    path_push(path, st.m_filename);

    path_t *dir = path_clone(path);
    path_pop(dir);

    if (file_exists(path_get(path))) {
        path_free(menu->browser.select_file);
        menu->browser.select_file = path_clone(path);
        menu_show_error(menu, "This file was already extracted.");
    } else if (directory_create(path_get(dir))) {
        menu_show_error(menu, "The folder can't be created.\n\nThe SD card may be full.");
    } else {
        FILE *file = safe_file_open(path_get(path));
        if (file) {
            struct utimbuf mtime = { st.m_time, st.m_time };
            if (!mz_zip_reader_extract_to_callback(
                &menu->browser.zip,
                st.m_file_index,
                mz_zip_file_write_callback,
                file, 0)) {
                safe_file_discard(file, path_get(path));
                menu_show_error(menu, "The archive is damaged.\n\nCopy it to the SD card again.");
            } else if (!safe_file_commit(file, path_get(path))) {
                menu_show_error(menu, "The file can't be written.\n\nThe SD card may be full.");
            } else {
                utime(path_get(path), &mtime);
                rom_info_forget_missing();
                disk_library_forget();
                library_check_set_there(path_get(path));
                game_check_forget();
                browser_grid_forget_missing();
                path_free(menu->browser.select_file);
                menu->browser.select_file = path_clone(path);
                menu->next_mode = MENU_MODE_BROWSER;
            }
        } else {
            menu_show_error(menu, "The file can't be written.\n\nThe SD card may be full.");
        }
    }

    path_free(path);
    path_free(dir);
}

static void process (menu_t *menu) {
    if (menu->actions.enter && !st.m_is_directory && st.m_is_supported) {
        sound_play_effect(SFX_ENTER);
        menu->load_pending.extract_file = true;
    } else if (menu->actions.back) {
        sound_play_effect(SFX_EXIT);
        menu->next_mode = MENU_MODE_BROWSER;
    }
}

static void draw (menu_t *menu, surface_t *d) {
    canvas_begin(d);

    ui_components_background_draw();

    if (menu->load_pending.extract_file) {
        ui_components_loader_draw(0.0f, "Extracting...");
    } else {
        ui_components_layout_draw();

        file_info_t info = {
            st.m_is_directory,
            true,
            st.m_is_encrypted,
            st.m_time,
            st.m_uncomp_size,
            st.m_comp_size,
            st.m_crc32
        };
        ui_components_file_info_draw(st.m_filename, &info);

        if (st.m_comment_size > 0) {
            ui_components_main_text_draw(
                STL_DEFAULT,
                ALIGN_LEFT, VALIGN_BOTTOM,
                " Comment:\n"
                "\n"
                "%s",
                st.m_comment
            );
        }

        ui_components_actions_bar_text_draw(
            STL_DEFAULT,
            ALIGN_LEFT, VALIGN_TOP,
            st.m_is_supported ? "A: Extract\nB: Back" : "\nB: Back"
        );
    }

    canvas_show();
}


void view_extract_file_init (menu_t *menu) {
    if (!mz_zip_reader_file_stat(&menu->browser.zip, menu->browser.entry->index, &st)) {
        menu_show_error(menu, "The archive can't be read.\n\nCopy it to the SD card again.");
    }
}

void view_extract_file_display (menu_t *menu, surface_t *display) {
    process(menu);

    draw(menu, display);

    if (menu->load_pending.extract_file) {
        menu->load_pending.extract_file = false;
        extract(menu);
    }
}
