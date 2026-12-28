// Where the images of games are looked for, and which errors are worth another try.
#define _GNU_SOURCE
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <surface.h>
#include <unistd.h>

// Too much of the menu is behind these files.
#define UI_COMPONENTS_H__
#define COMPONENTS_CONSTANTS_H__
#define ROM_METADATA_H__
#define ASYNC_FILE_H__
#define CANVAS_H__
#define CachedAddr(x)   (x)
#define data_cache_hit_writeback_invalidate(address, size) ((void)0)
#define data_cache_hit_invalidate(address, size) ((void)0)
#define canvas_call_deferred(function, arg)     function(arg)
#define canvas_alloc_picture(width, height)     surface_alloc(FMT_RGBA16, width, height)
enum { BOXART_WIDTH_MAX = 158, BOXART_HEIGHT_MAX = 158, BOXART_WIDTH_DD = 129, BOXART_HEIGHT_DD = 112, BOXART_WIDTH = 158, BOXART_HEIGHT = 112,
    BOXART_X, BOXART_Y, BOXART_X_JP, BOXART_Y_JP, BOXART_X_DD, BOXART_Y_DD };
#define BACKGROUND_READ_COPY_SIZE   (128 * 1024)
typedef struct { int unused; } async_file_t;
typedef enum { BACKGROUND_READ_RUNNING, BACKGROUND_READ_DONE, BACKGROUND_READ_FAILED } background_read_state_t;
#define async_file_open(async, file, path)      ((void)(async))
#define async_file_cancel(async)                ((void)(async))
#define async_file_read(...)                    (true)
#define async_file_poll(async)                  ((void)(async), BACKGROUND_READ_FAILED)
typedef enum { IMAGE_GAMEPAK_FRONT, IMAGE_GAMEPAK_BACK, IMAGE_BOXART_FRONT, IMAGE_BOXART_BACK, IMAGE_BOXART_LEFT, IMAGE_BOXART_RIGHT,
    IMAGE_BOXART_BOTTOM, IMAGE_BOXART_TOP, IMAGE_BOX_FRONT, IMAGE_BOX_BACK, IMAGE_BOX_TOP, IMAGE_BOX_LEFT, IMAGE_BOX_RIGHT } file_image_type_t;
#include "box_pack.h"
typedef struct component_boxart { bool loading; surface_t *image; char *path; bool is_scan, is_packed; box_pack_entry_t packed; surface_t reserved; bool try_again; } component_boxart_t;
typedef struct { float x, y, width, height; } component_rect_t;
typedef struct {
    uint64_t check_code;
    char game_code[4];
    char title[21];
    file_image_type_t image;
    int step;
    char *directory;
    bool failed;
} boxart_search_t;
#define BOXART_NEXT_TO_GAME (3)
#define BOXART_IN_METADATA  (12)
#define BOXART_LOADING_COLOR            0
#define ui_components_box_draw(...)     ((void)0)
#define canvas_image(...)               ((void)0)

static directory_t folder;
static directory_result_t folder_result = DIRECTORY_MISSING;
static int looks;
static const char *image_on_card = "";

directory_result_t directory_first(directory_t *directory, const char *path) { looks++; *directory = folder; return folder_result; }
directory_result_t directory_next(directory_t *directory) { return DIRECTORY_COMPLETE; }

#include "path.c"
#include "native_image.c"
void ui_components_boxart_search_start(boxart_search_t *search, uint64_t check_code, const char *game_code, const char *rom_title, file_image_type_t image);
bool ui_components_boxart_search_continue(boxart_search_t *search, const char *storage_prefix, component_boxart_t **boxart);
file_state_t ui_components_boxart_find_packed(const char *storage_prefix, const char *directory, file_image_type_t view, box_pack_entry_t *entry);
path_t *rom_metadata_own_directory(const char *prefix, uint64_t check_code);
#include "ui_components/boxart.c"

path_t *rom_metadata_own_directory(const char *prefix, uint64_t check_code) { return NULL; }
static size_t largest_piece = 1 << 20, free_memory = 1 << 20;
bool memory_is_free(size_t size) { return size <= largest_piece; }
size_t memory_left(void) { return free_memory; }
static bool asked_after_picture;
bool memory_is_free_in_pieces(size_t size, size_t piece) {
    asked_after_picture = native_surface && native_surface->buffer;
    return piece <= largest_piece && size <= free_memory;
}
bool file_exists(char *path) { return false; }
bool directory_create(char *path) { return false; }
bool file_rename(const char *from, const char *to) { return true; }
bool file_recreate(const char *path) { return true; }
bool file_delete(const char *path) { return true; }
char *file_basename(char *path) { return strrchr(path, '/') + 1; }
static file_state_t card_state = FILE_MISSING;      // Of all other files
file_state_t file_get_state(const char *path, int64_t *size) { looks++; return strcmp(path, image_on_card) == 0 ? FILE_FOUND : card_state; }

static int packed_picture = -1, pack_looks;         // The only picture in the pack
static file_state_t pack_state = FILE_FOUND;
file_state_t box_pack_find(const char *prefix, const char *directory, box_pack_picture_t picture, box_pack_entry_t *entry) {
    pack_looks++;
    if (pack_state != FILE_FOUND || strcmp(directory, "sd:/menu/metadata/homebrew/Game") != 0 || (int)picture != packed_picture) {
        return pack_state == FILE_FOUND ? FILE_MISSING : pack_state;
    }
    *entry = (box_pack_entry_t) { .offset = 512, .width = 8, .height = 4 };
    return FILE_FOUND;
}
static int pack_opens;
FILE *box_pack_open(void) { pack_opens++; return NULL; }
const char *box_pack_get_path(void) { return ""; }
void box_pack_add_to_checksum(box_pack_checksum_t *checksum, const void *data, size_t size) { }
png_err_t png_decoder_start(char *path, int width, int height, png_callback_t *callback, void *data) { return PNG_ERR_NO_FILE; }
void png_decoder_abort(void) { }
bool png_decoder_is_busy(void) { return false; }
bool sound_allows_card_work(int *waited) { return true; }

static bool has_image(const char *code, const char *title) {
    looks = 0;
    component_boxart_t *image = ui_components_boxart_init("sd:/", 0, code, title, IMAGE_BOXART_FRONT);
    bool found = image != NULL;
    ui_components_boxart_free(image);
    return found;
}

enum { NOWHERE, LOOSE, PACKED, PACKED_SCAN };

/** Without memory a picture is missing for now, and nothing is allocated for it. */
static void test_no_memory(void) {
    image_on_card = "sd:/menu/metadata/homebrew/Game/boxart_front.png";
    component_boxart_t *image = ui_components_boxart_init("sd:/", 0, "NEDE", "Game", IMAGE_BOXART_FRONT);
    assert(image && image->loading);
    free_memory = KEEP_FREE + PICTURE_BYTES - 1;
    ui_components_boxart_poll();
    assert(!image->loading && !image->image && image->try_again && !native_file && !decoding);
    ui_components_boxart_free(image);
    image_on_card = "";
    free_memory = 1 << 20;
}

static int find_side(file_image_type_t side) {
    looks = pack_looks = 0;
    component_boxart_t *image = ui_components_boxart_init("sd:/", 0, "NEDE", "Game", side);
    int place = !image ? NOWHERE : !image->is_packed ? LOOSE : image->is_scan ? PACKED_SCAN : PACKED;
    assert(place < PACKED || (image->loading && image->packed.offset == 512));
    ui_components_boxart_free(image);
    return place;
}

static void test_pack(void) {
    // The large sides are only in the pack, so no other file is looked for.
    const box_pack_picture_t large[] = { BOX_PACK_LARGE_FRONT, BOX_PACK_LARGE_BACK, BOX_PACK_LARGE_TOP, BOX_PACK_LARGE_LEFT, BOX_PACK_LARGE_RIGHT };
    for (int i = 0; i < 5; i++) {
        packed_picture = large[i];
        assert(find_side(IMAGE_BOX_FRONT + i) == PACKED_SCAN && looks == 0 && !ui_components_boxart_try_later());
        packed_picture = -1;
        assert(find_side(IMAGE_BOX_FRONT + i) == NOWHERE && looks == 0 && !ui_components_boxart_try_later());
    }

    // The small ones come from the pack when they are missing on the card.
    const struct { file_image_type_t image; box_pack_picture_t picture; } small[] = { { IMAGE_BOXART_BACK, BOX_PACK_BACK },
        { IMAGE_BOXART_TOP, BOX_PACK_TOP }, { IMAGE_BOXART_LEFT, BOX_PACK_LEFT }, { IMAGE_BOXART_RIGHT, BOX_PACK_RIGHT } };
    for (int i = 0; i < 4; i++) {
        packed_picture = small[i].picture;
        assert(find_side(small[i].image) == PACKED && looks == 1);
    }
    packed_picture = BOX_PACK_BACK;
    image_on_card = "sd:/menu/metadata/homebrew/Game/boxart_back.png";
    assert(find_side(IMAGE_BOXART_BACK) == LOOSE && pack_looks == 0);
    image_on_card = "";

    // Not when the card could not be read, because there may be a file.
    card_state = FILE_ERROR;
    assert(find_side(IMAGE_BOXART_BACK) == NOWHERE && pack_looks == 0 && ui_components_boxart_try_later());
    card_state = FILE_MISSING;
    pack_state = FILE_ERROR;
    assert(find_side(IMAGE_BOXART_BACK) == NOWHERE && ui_components_boxart_try_later());
    assert(find_side(IMAGE_BOX_LEFT) == NOWHERE && ui_components_boxart_try_later());
    pack_state = FILE_FOUND;

    // The front is never in the pack.
    assert(find_side(IMAGE_BOXART_FRONT) == NOWHERE && pack_looks == 0 && !ui_components_boxart_try_later());
}

static native_image_error_t open_native(int size) {
    const char *name = "test_boxart.nimg";
    FILE *f = fopen(name, "wb");
    fwrite("NIMG\0\0\0\2\0\0\0\2\0\0\0\10", 1, size, f);
    fclose(f);
    int width, height;
    f = native_image_open_header(name, 0, 0, &width, &height, NULL);
    if (f) {
        fclose(f);
    }
    unlink(name);
    return native_image_get_last_error();
}

int main(void) {
    // No file can have such a name, so the card isn't asked.
    const char *bad[] = { "What?", "A:B", "Star*", "\"Quote\"", "<", ">", "|", "\x83\x7D\x83\x8A\x83\x49", "Cut \xC3", "\x7F", "", "    ", "..", NULL };
    for (int i = 0; i < 13; i++) {
        assert(!has_image("NEDE", bad[i]) && !ui_components_boxart_try_later() && looks == 0);
    }
    assert(!has_image("NEDE", NULL) && !ui_components_boxart_try_later());

    image_on_card = "sd:/menu/metadata/homebrew/Pok\xC3\xA9mon_64/boxart_front.png";
    assert(has_image("NEDE", "Pok\xC3\xA9mon/64"));
    assert(!has_image("NEDE", "Other") && looks == 1 && !ui_components_boxart_try_later());

    // The same for a game code. Only an error of the card is worth another try.
    folder_result = DIRECTORY_ERROR;
    folder.has_bad_name = true;
    assert(!has_image("N?*E", "") && !ui_components_boxart_try_later());
    folder = (directory_t) { .is_damaged = true };
    assert(!has_image("NADE", "") && !ui_components_boxart_try_later());
    folder_result = DIRECTORY_MISSING;
    assert(!has_image("NABE", "") && !ui_components_boxart_try_later());
    folder_result = DIRECTORY_ERROR;
    folder = (directory_t) {0};
    assert(!has_image("NACE", "") && ui_components_boxart_try_later());

    test_pack();
    test_no_memory();

    // The large pictures of the 3D box need much memory. It is in many pieces.
    component_boxart_t scan = { .is_scan = true, .is_packed = true, .packed = { .width = 320, .height = 220 } };
    largest_piece = 335 * 1024;
    open_packed_image(&scan);
    assert(pack_opens == 1 && asked_after_picture);     // The picture is not taken from what has to stay free
    free_memory = 280 * 1024;
    open_packed_image(&scan);
    assert(pack_opens == 1);
    scan.is_scan = false;
    open_packed_image(&scan);
    assert(pack_opens == 2);
    // Memory that was taken before is used, also if nothing else is left now.
    scan.is_scan = true;
    largest_piece = 335 * 1024;
    assert(ui_components_boxart_reserve(&scan));
    free_memory = 0;
    open_packed_image(&scan);
    assert(pack_opens == 3 && !scan.reserved.buffer);

    // A file that is too short is broken for good.
    assert(open_native(0) == NATIVE_IMAGE_ERR_INVALID_HEADER);
    assert(open_native(15) == NATIVE_IMAGE_ERR_INVALID_HEADER);
    assert(open_native(16) == NATIVE_IMAGE_OK);

    free(thumbnail_directory);
    return 0;
}
