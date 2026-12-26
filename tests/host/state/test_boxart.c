/* Which image of a game is shown when a folder for one exact ROM has only some files. */

#include <sys/stat.h>
#include <unistd.h>

#include <libdragon.h>

#include "host.h"
#include "surface.h"

// What boxart.c needs from the parts that draw and decode. Nothing is loaded here.
#define UI_COMPONENTS_H__
#define COMPONENTS_CONSTANTS_H__
#define MENU_NATIVE_IMAGE_H__
#define PNG_DECODER_H__
#define MEMORY_H__
typedef enum {
    IMAGE_BOXART_FRONT, IMAGE_BOXART_BACK, IMAGE_BOXART_TOP, IMAGE_BOXART_BOTTOM, IMAGE_BOXART_LEFT, IMAGE_BOXART_RIGHT,
    IMAGE_GAMEPAK_FRONT, IMAGE_GAMEPAK_BACK,
} file_image_type_t;
typedef struct { char *path; surface_t *image; bool loading, try_again; } component_boxart_t;
typedef struct {
    uint64_t check_code; char game_code[4], title[21]; file_image_type_t image; int step; char *directory; bool failed;
} boxart_search_t;
typedef struct { int x, y, width, height; } component_rect_t;
typedef struct { int unused; } async_file_t;
typedef enum { BACKGROUND_READ_RUNNING, BACKGROUND_READ_DONE, BACKGROUND_READ_ERROR } background_read_state_t;
typedef enum { PNG_OK, PNG_ERR_BUSY, PNG_ERR_READ, PNG_ERR_OUT_OF_MEM } png_err_t;
typedef enum { NATIVE_IMAGE_OK, NATIVE_IMAGE_ERR_READ_HEADER_FAILED, NATIVE_IMAGE_ERR_BUFFER_ALLOC_FAILED } native_image_error_t;
enum { BOXART_NEXT_TO_GAME = 3, BOXART_IN_METADATA = 12 };
enum {
    BOXART_X, BOXART_Y, BOXART_X_JP, BOXART_Y_JP, BOXART_X_DD, BOXART_Y_DD, BOXART_WIDTH, BOXART_HEIGHT, BOXART_WIDTH_DD, BOXART_HEIGHT_DD,
    BOXART_WIDTH_MAX, BOXART_HEIGHT_MAX, BOXART_LOADING_COLOR, NATIVE_IMAGE_HEADER_SIZE,
};
#define surface_free(...)                   ((void)0)
#define canvas_call_deferred(call, image)   call(image)
#define canvas_image(...)                   ((void)0)
#define ui_components_box_draw(...)         ((void)0)
#define memory_is_free(size)                true
#define native_image_save(...)              ((void)0)
#define native_image_open(...)              ((FILE *)NULL)
#define native_image_open_sidecar(...)      ((FILE *)NULL)
#define native_image_get_last_error()       NATIVE_IMAGE_OK
#define png_decoder_start(...)              PNG_ERR_BUSY
#define png_decoder_is_busy()               false
#define png_decoder_abort()                 ((void)0)
#define async_file_cancel(...)              ((void)0)
#define async_file_read(...)                true
#define async_file_poll(...)                BACKGROUND_READ_DONE

static bool native_image_sidecar_exists (const char *path, const char *extension) {
    char sidecar[128];
    snprintf(sidecar, sizeof(sidecar), "%s%s", path, extension);
    return access(sidecar, F_OK) == 0;
}

#include "menu/ui_components/boxart.c"

#define CHECK_CODE  (0x1122334455667788)

bool directory_exists (char *path) {
    struct stat info;
    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

static const char *shown (uint64_t check_code, const char *code, file_image_type_t view) {
    static char path[128];
    path[0] = '\0';
    component_boxart_t *image = ui_components_boxart_init("./", check_code, code, NULL, view);
    if (image) {
        snprintf(path, sizeof(path), "%s", image->path + 2);
        ui_components_boxart_free(image);
    }
    return path;
}

int main (void) {
    CHECK(system("mkdir -p menu/metadata/N/K/T/E menu/metadata/rom/1122334455667788") == 0);
    write_file("menu/metadata/N/K/T/E/boxart_front.png", "x");
    write_file("menu/metadata/N/K/T/E/boxart_back.png.nimg", "x");
    const char *own = "menu/metadata/rom/1122334455667788/boxart_front.png";
    const char *front = "menu/metadata/N/K/T/E/boxart_front.png";

    // Only texts. A game without the folder needs as many checks as before.
    write_file("menu/metadata/rom/1122334455667788/hook.txt", "x");
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_FRONT), front) == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTP", IMAGE_BOXART_FRONT), front) == 0);
    CHECK(strcmp(shown(1, "NKTE", IMAGE_BOXART_FRONT), front) == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_TOP), "") == 0 && !ui_components_boxart_try_later());

    // Only an image, then both. What the folder doesn't have comes from the game.
    write_file(own, "x");
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_FRONT), own) == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_BACK), "menu/metadata/N/K/T/E/boxart_back.png") == 0);
    CHECK(strcmp(shown(1, "NKTE", IMAGE_BOXART_FRONT), front) == 0);
    CHECK(remove("menu/metadata/rom/1122334455667788/hook.txt") == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_FRONT), own) == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NOPE", IMAGE_BOXART_FRONT), own) == 0 && strcmp(shown(CHECK_CODE, "NOPE", IMAGE_BOXART_BACK), "") == 0);
    CHECK(rename(own, "menu/metadata/rom/1122334455667788/boxart_front.png.nimg") == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_FRONT), own) == 0);
    return 0;
}
