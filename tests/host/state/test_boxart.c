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
    IMAGE_GAMEPAK_FRONT, IMAGE_GAMEPAK_BACK, IMAGE_BOX_FRONT, IMAGE_BOX_BACK, IMAGE_BOX_TOP, IMAGE_BOX_LEFT, IMAGE_BOX_RIGHT,
} file_image_type_t;
#include "menu/box_pack.h"
typedef struct { char *path; surface_t *image; bool loading, try_again, is_scan, is_packed; box_pack_entry_t packed; surface_t reserved; } component_boxart_t;
typedef struct {
    uint64_t check_code; char game_code[4], title[21]; file_image_type_t image; int step; char *directory; bool failed;
} boxart_search_t;
typedef struct { int x, y, width, height; } component_rect_t;
typedef struct { int unused; } async_file_t;
typedef enum { BACKGROUND_READ_RUNNING, BACKGROUND_READ_DONE, BACKGROUND_READ_FAILED } background_read_state_t;
typedef enum { PNG_OK, PNG_ERR_BUSY, PNG_ERR_READ, PNG_ERR_BAD_FILE, PNG_ERR_OUT_OF_MEM } png_err_t;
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
#define memory_left()                       ((size_t)1 << 20)
#define memory_is_free_in_pieces(size, piece)   true
#define native_image_save(...)              ((void)0)
#define native_image_open(...)              ((FILE *)NULL)
#define native_image_open_sidecar(...)      ((FILE *)NULL)
#define native_image_get_last_error()       NATIVE_IMAGE_OK
#define png_decoder_start(...)              PNG_ERR_BUSY
#define png_decoder_is_busy()               false
#define png_decoder_abort()                 ((void)0)
#define BACKGROUND_READ_COPY_SIZE           (128 * 1024)
#define async_file_open(...)                ((void)0)
#define surface_alloc(format, w, h)         ((surface_t) { w, h, (w) * 2, NULL })
#define CachedAddr(address)                 (address)
#define data_cache_hit_invalidate(...)      ((void)0)
#define ALIGN(size, step)                   (size)
#define async_file_cancel(...)              ((void)0)
#define async_file_read(...)                true
#define async_file_poll(...)                BACKGROUND_READ_DONE

static bool native_image_sidecar_exists (const char *path, const char *extension) {
    char sidecar[128];
    snprintf(sidecar, sizeof(sidecar), "%s%s", path, extension);
    return access(sidecar, F_OK) == 0;
}

file_state_t ui_components_boxart_find_packed (const char *storage_prefix, const char *directory, file_image_type_t view, box_pack_entry_t *entry);
#include "menu/ui_components/boxart.c"

#define CHECK_CODE  (0x1122334455667788)

// The pack has the large front, the large back and the top of one game.
static file_state_t pack_state = FILE_FOUND;
static bool pack_has_own = false;       // The large back of the exact ROM too
static char packed_directory[64];
file_state_t box_pack_find (const char *storage_prefix, const char *directory, box_pack_picture_t picture, box_pack_entry_t *entry) {
    bool is_there = strcmp(directory, "./menu/metadata/N/K/T/E") == 0 && (picture == BOX_PACK_LARGE_FRONT || picture == BOX_PACK_LARGE_BACK || picture == BOX_PACK_TOP);
    is_there |= pack_has_own && strcmp(directory, "./menu/metadata/rom/1122334455667788") == 0 && picture == BOX_PACK_LARGE_BACK;
    snprintf(packed_directory, sizeof(packed_directory), "%s", directory);
    *entry = (box_pack_entry_t) { .offset = 512, .width = 8, .height = 4 };
    return pack_state != FILE_FOUND || is_there ? pack_state : FILE_MISSING;
}
bool sound_allows_card_work (int *waited) { return true; }
FILE *box_pack_open (void) { return NULL; }
const char *box_pack_get_path (void) { return ""; }
void box_pack_add_to_checksum (box_pack_checksum_t *checksum, const void *data, size_t size) { }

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
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_BOTTOM), "") == 0 && !ui_components_boxart_try_later());

    // From the pack, also for the ROM with its own folder.
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_TOP), "menu/metadata/N/K/T/E/boxart_top.png") == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOX_FRONT), "menu/metadata/N/K/T/E/box_front") == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOX_BACK), "menu/metadata/N/K/T/E/box_back") == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOX_LEFT), "") == 0 && !ui_components_boxart_try_later());
    // First for the exact ROM, then for the folder that loose images come from: another region if there is none for this one.
    pack_has_own = true;
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOX_BACK), "menu/metadata/rom/1122334455667788/box_back") == 0);
    CHECK(strcmp(packed_directory, "./menu/metadata/rom/1122334455667788") == 0);
    CHECK(strcmp(shown(1, "NKTE", IMAGE_BOX_BACK), "menu/metadata/N/K/T/E/box_back") == 0);
    pack_has_own = false;
    CHECK(strcmp(shown(1, "NKTP", IMAGE_BOX_BACK), "menu/metadata/N/K/T/E/box_back") == 0 && strcmp(packed_directory, "./menu/metadata/N/K/T/E") == 0);
    pack_state = FILE_ERROR;
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOX_BACK), "") == 0 && ui_components_boxart_try_later());
    pack_state = FILE_FOUND;

    // Only an image, then both. What the folder doesn't have comes from the game.
    write_file(own, "x");
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_FRONT), own) == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_BACK), "menu/metadata/N/K/T/E/boxart_back.png") == 0);
    CHECK(strcmp(shown(1, "NKTE", IMAGE_BOXART_FRONT), front) == 0);
    // The large front in the pack shows the original.
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOX_FRONT), "") == 0 && strcmp(shown(1, "NKTE", IMAGE_BOX_FRONT), "menu/metadata/N/K/T/E/box_front") == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOX_BACK), "menu/metadata/N/K/T/E/box_back") == 0);
    CHECK(remove("menu/metadata/rom/1122334455667788/hook.txt") == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_FRONT), own) == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NOPE", IMAGE_BOXART_FRONT), own) == 0 && strcmp(shown(CHECK_CODE, "NOPE", IMAGE_BOXART_BACK), "") == 0);
    CHECK(rename(own, "menu/metadata/rom/1122334455667788/boxart_front.png.nimg") == 0);
    CHECK(strcmp(shown(CHECK_CODE, "NKTE", IMAGE_BOXART_FRONT), own) == 0);
    return 0;
}
