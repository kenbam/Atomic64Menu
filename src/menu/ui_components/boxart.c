/**
 * @file boxart.c
 * @brief Implementation of the boxart UI component.
 * @ingroup ui_components
 *
 * Images are found when a component is created and loaded one at a time from
 * ui_components_boxart_poll(), which runs between frames. Recent images stay in memory and
 * are shared with the components that show them.
 */

#define _GNU_SOURCE
#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../box_pack.h"
#include "../menu_paths.h"
#include "../native_image.h"
#include "../path.h"
#include "../png_decoder.h"
#include "../rom_metadata.h"
#include "../sound.h"
#include "../ui_components.h"
#include "constants.h"
#include "utils/fs.h"
#include "utils/hash.h"
#include "utils/memory.h"
#include "utils/utils.h"

#define OLD_BOXART_DIRECTORY    "menu/boxart"
#define HOMEBREW_DIRECTORY      "homebrew"
#define NATIVE_SIDECAR          ".nimg"

#define IMAGE_CACHE_SIZE        (8)
#define KEEP_FREE               (48 * 1024)     // libdragon stops the console when it gets no memory
#define PICTURE_BYTES           (BOXART_WIDTH_MAX * BOXART_HEIGHT_MAX * 2)
#define DECODER_BYTES           (56 * 1024)     // While it reads a PNG
#define CACHE_FREE_BYTES        (256 * 1024)    // With less, images are not kept
#define SCAN_FREE_BYTES         (288 * 1024)    // Two recorded scenes of the 3D box, 115 KB each, its hints and a text. With less, the box stays with the small images.
#define SCAN_FREE_PIECE         (36 * 1024)     // The scene takes pieces of up to 33 KB, and more are often not free in one
#define READ_PART_SIZE          (BACKGROUND_READ_COPY_SIZE / 2)     // Larger reads than the background can take stop the menu
#define CHECK_PART_SIZE         (12 * 1024)     // Per frame, takes less than 1 ms. A multiple of 16.
#define DIRECTORY_CACHE_SIZE    (32)
#define LOAD_QUEUE_SIZE         (40)    // All covers of the grid, and the page of a game

/** An image shared by the cache and the components. `surface` must stay first. */
typedef struct {
    surface_t surface;
    int references;
} shared_image_t;

typedef struct {
    char *path;
    surface_t *image;
    uint32_t last_used;
} cached_image_t;

typedef struct {
    char code[3];       // Game code without the region
    char region;        // Region this was looked up for
    bool used;
    char directory[48]; // Empty when the game has no images. Not on the heap, where it would split the memory between covers.
} cached_directory_t;

static cached_image_t image_cache[IMAGE_CACHE_SIZE];
static uint32_t image_cache_clock = 0;

static cached_directory_t directory_cache[DIRECTORY_CACHE_SIZE];
static int directory_cache_next = 0;

static component_boxart_t *load_queue[LOAD_QUEUE_SIZE];
static FILE *native_file = NULL;            // Of the first in the queue, opened in one poll and read in the next
static surface_t *native_surface = NULL;
static async_file_t native_async;
static bool native_reading = false;
static uint32_t native_start = 0;           // Where the pixels are in the file
static size_t native_done = 0;              // Bytes of the pixels that were read
static box_pack_checksum_t native_checksum;  // Of a picture in the pack
static size_t native_checked = 0;           // Bytes that are in it
static bool native_failed = false;          // The card could not be read
static int load_queue_count = 0;
static bool decoding = false;   // The first component in the queue owns the PNG decoder

static char *thumbnail_directory = NULL;
static char *thumbnail_save_path = NULL;
static surface_t *thumbnail_save_image = NULL;


static void image_free (void *arg) {
    surface_t *image = arg;
    surface_free(image);
    free(image);
}

/** Take ownership of a loaded surface. Frees it and returns NULL when out of memory. */
static surface_t *image_share (surface_t *surface) {
    shared_image_t *shared = malloc(sizeof(shared_image_t));
    if (!shared) {
        image_free(surface);
        return NULL;
    }
    shared->surface = *surface;
    shared->references = 1;
    free(surface);
    return &shared->surface;
}

static surface_t *image_retain (surface_t *image) {
    ((shared_image_t *)image)->references++;
    return image;
}

static void image_release (surface_t *image) {
    if (image && --((shared_image_t *)image)->references == 0) {
        // The frame that was just queued may still draw it.
        canvas_call_deferred(image_free, image);
    }
}

static surface_t *image_cache_get (const char *path) {
    for (int i = 0; i < IMAGE_CACHE_SIZE; i++) {
        if (image_cache[i].path && strcmp(image_cache[i].path, path) == 0) {
            image_cache[i].last_used = ++image_cache_clock;
            return image_retain(image_cache[i].image);
        }
    }
    return NULL;
}

bool ui_components_boxart_forget_oldest (void) {
    cached_image_t *oldest = NULL;
    for (int i = 0; i < IMAGE_CACHE_SIZE; i++) {
        if (image_cache[i].path && (!oldest || image_cache[i].last_used < oldest->last_used)) {
            oldest = &image_cache[i];
        }
    }
    if (!oldest) {
        return false;
    }
    free(oldest->path);
    image_release(oldest->image);
    *oldest = (cached_image_t) { 0 };
    return true;
}

static void image_cache_put (const char *path, surface_t *image) {
    if (!memory_is_free(CACHE_FREE_BYTES)) {
        ui_components_boxart_forget_oldest();
        return;
    }
    cached_image_t *slot = &image_cache[0];
    for (int i = 0; i < IMAGE_CACHE_SIZE; i++) {
        if (!image_cache[i].path) {
            slot = &image_cache[i];
            break;
        }
        if (image_cache[i].last_used < slot->last_used) {
            slot = &image_cache[i];
        }
    }

    char *key = strdup(path);
    if (!key) {
        return;
    }
    free(slot->path);
    image_release(slot->image);
    *slot = (cached_image_t) {
        .path = key,
        .image = image_retain(image),
        .last_used = ++image_cache_clock,
    };
}

static char *thumbnail_path (const char *image_path) {
    if (!thumbnail_directory) {
        return NULL;
    }
    char *path = NULL;
    if (asprintf(&path, "%s/bx_%016" PRIx64 ".cache", thumbnail_directory, fnv1a64_str(image_path)) < 0) {
        return NULL;
    }
    return path;
}

/** Find the image directory of a game below `base`, preferring its own region. After a read error, `failed` is true. */
static char *find_directory (const char *storage_prefix, const char *base, const char *game_code, bool *failed) {
    char game[8];
    snprintf(game, sizeof(game), "%c/%c/%c", game_code[0], game_code[1], game_code[2]);

    path_t *path = path_init(storage_prefix, base);
    path_push(path, game);

    const char regions[] = { game_code[3], 'E', 'P', 'J', 'U', 'A' };
    size_t best = sizeof(regions);

    directory_t directory;
    directory_result_t result = directory_first(&directory, path_get(path));
    bool exists = result == DIRECTORY_MORE;
    for (; result == DIRECTORY_MORE; result = directory_next(&directory)) {
        if (directory.is_directory && directory.name[1] == '\0') {
            const char *match = memchr(regions, directory.name[0], sizeof(regions));
            if (match && (size_t)(match - regions) < best) {
                best = match - regions;
            }
        }
    }
    *failed |= result == DIRECTORY_ERROR && !directory.has_bad_name && !directory.is_damaged;

    if (best < sizeof(regions)) {
        path_push(path, (char[]) { regions[best], '\0' });
    }
    char *found = exists ? strdup(path_get(path)) : NULL;
    path_free(path);
    return found;
}

/** The rules of FatFs. Looking for any other name fails like a card that can't be read. */
static bool is_file_name (const char *name) {
    if (!name[strspn(name, " .")]) {
        return false;
    }
    for (const uint8_t *c = (const uint8_t *)name; *c; c++) {
        int more = *c < 0x80 ? 0 : *c >= 0xC2 && *c < 0xE0 ? 1 : (*c & 0xF0) == 0xE0 ? 2 : *c >= 0xF0 && *c < 0xF5 ? 3 : -1;
        if (more < 0 || *c < 0x20 || *c == 0x7F || strchr("\"*:<>?|/\\", *c)) {
            return false;
        }
        for (; more > 0; more--) {
            if ((*++c & 0xC0) != 0x80) {
                return false;
            }
        }
    }
    return true;
}

/** Homebrew has no unique game code, so its directory is named after the title. */
static char *homebrew_directory (const char *storage_prefix, const char *rom_title) {
    char title[21];
    snprintf(title, sizeof(title), "%s", rom_title);
    for (char *c = title; *c; c++) {
        if (*c == '/' || *c == '\\' || (unsigned char)*c < 0x20) {
            *c = '_';
        }
    }
    if (!is_file_name(title)) {
        return NULL;
    }

    path_t *path = path_init(storage_prefix, MENU_DIR_METADATA "/" HOMEBREW_DIRECTORY);
    path_push(path, title);
    char *directory = strdup(path_get(path));
    path_free(path);
    return directory;
}

static bool try_later = false;      // The last image could not be looked for

bool ui_components_boxart_try_later (void) {
    return try_later;
}

/** Returns NULL if it isn't known. The directory is empty for a game without images. */
static const cached_directory_t *find_cached_directory (const char *game_code) {
    for (int i = 0; i < DIRECTORY_CACHE_SIZE; i++) {
        const cached_directory_t *entry = &directory_cache[i];
        if (entry->used && memcmp(entry->code, game_code, 3) == 0 && entry->region == game_code[3]) {
            return entry;
        }
    }
    return NULL;
}

static void cache_directory (const char *game_code, const char *directory) {
    if (directory && strlen(directory) >= sizeof(directory_cache[0].directory)) {
        return;
    }
    cached_directory_t *entry = &directory_cache[directory_cache_next];
    directory_cache_next = (directory_cache_next + 1) % DIRECTORY_CACHE_SIZE;
    *entry = (cached_directory_t) { .region = game_code[3], .used = true };
    memcpy(entry->code, game_code, 3);
    strcpy(entry->directory, directory ? directory : "");
}

/** Returns -1 if the pack never has it. */
static int get_packed_picture (file_image_type_t view) {
    switch (view) {
        case IMAGE_BOX_FRONT: return BOX_PACK_LARGE_FRONT;
        case IMAGE_BOX_BACK: return BOX_PACK_LARGE_BACK;
        case IMAGE_BOX_TOP: return BOX_PACK_LARGE_TOP;
        case IMAGE_BOX_LEFT: return BOX_PACK_LARGE_LEFT;
        case IMAGE_BOX_RIGHT: return BOX_PACK_LARGE_RIGHT;
        case IMAGE_BOXART_BACK: return BOX_PACK_BACK;
        case IMAGE_BOXART_TOP: return BOX_PACK_TOP;
        case IMAGE_BOXART_LEFT: return BOX_PACK_LEFT;
        case IMAGE_BOXART_RIGHT: return BOX_PACK_RIGHT;
        default: return -1;
    }
}

file_state_t ui_components_boxart_find_packed (const char *storage_prefix, const char *directory, file_image_type_t view, box_pack_entry_t *entry) {
    int picture = get_packed_picture(view);
    box_pack_entry_t found;
    return picture < 0 ? FILE_MISSING : box_pack_find(storage_prefix, directory, picture, entry ? entry : &found);
}

static const char *image_file_name (file_image_type_t view) {
    switch (view) {
        case IMAGE_GAMEPAK_FRONT: return "gamepak_front.png";
        case IMAGE_GAMEPAK_BACK: return "gamepak_back.png";
        case IMAGE_BOXART_BACK: return "boxart_back.png";
        case IMAGE_BOXART_LEFT: return "boxart_left.png";
        case IMAGE_BOXART_RIGHT: return "boxart_right.png";
        case IMAGE_BOXART_BOTTOM: return "boxart_bottom.png";
        case IMAGE_BOXART_TOP: return "boxart_top.png";
        case IMAGE_BOX_FRONT: return "box_front";
        case IMAGE_BOX_BACK: return "box_back";
        case IMAGE_BOX_TOP: return "box_top";
        case IMAGE_BOX_LEFT: return "box_left";
        case IMAGE_BOX_RIGHT: return "box_right";
        default: return "boxart_front.png";
    }
}

/** Take the first component off the queue and give it its image. `surface` is NULL after an error. */
static component_boxart_t *finish_first (surface_t *surface, png_err_t err) {
    component_boxart_t *b = load_queue[0];
    load_queue_count--;
    memmove(&load_queue[0], &load_queue[1], load_queue_count * sizeof(load_queue[0]));

    b->loading = false;
    b->image = surface ? image_share(surface) : NULL;
    b->try_again = !b->image && (native_failed || err == PNG_ERR_READ || err == PNG_ERR_OUT_OF_MEM || err == PNG_OK);
    native_failed = false;
    surface_free(&b->reserved);      // Not used if the image was cached, or its file did not open
    if (b->image && !b->is_scan) {   // They are too large to keep
        image_cache_put(b->path, b->image);
    }
    return b;
}

static void png_callback (png_err_t err, surface_t *surface, void *data) {
    (void)data;
    decoding = false;
    component_boxart_t *b = finish_first(err == PNG_OK ? surface : NULL, err);

    // Written from a later poll, so that it does not add to the time of this one.
    if (b->image && !thumbnail_save_image) {
        thumbnail_save_path = thumbnail_path(b->path);
        if (thumbnail_save_path) {
            thumbnail_save_image = image_retain(b->image);
        }
    }
}

static void save_thumbnail (void) {
    directory_create(thumbnail_directory);
    native_image_save(thumbnail_save_path, thumbnail_save_image);
    free(thumbnail_save_path);
    thumbnail_save_path = NULL;
    image_release(thumbnail_save_image);
    thumbnail_save_image = NULL;
}

static void close_native_file (void) {
    async_file_cancel(&native_async);
    native_reading = false;
    native_done = native_checked = 0;
    fclose(native_file);
    native_file = NULL;
}

static void free_native_surface (void) {
    surface_free(native_surface);
    free(native_surface);
    native_surface = NULL;
}

bool ui_components_boxart_has_reserve (size_t more) {
    return memory_is_free_in_pieces(SCAN_FREE_BYTES + more, SCAN_FREE_PIECE);
}

bool ui_components_boxart_reserve (component_boxart_t *b) {
    if (!b->reserved.buffer) {
        b->reserved = surface_alloc(FMT_RGBA16, b->packed.width, b->packed.height);
    }
    return b->reserved.buffer != NULL;
}

bool ui_components_boxart_has_room_for_scan (size_t bytes) {
    void *volatile image = malloc(bytes);   // See memory_is_free()
    bool has_room = image && ui_components_boxart_has_reserve(0);
    free(image);
    return has_room;
}

static bool open_packed_image (component_boxart_t *b) {
    native_surface = calloc(1, sizeof(*native_surface));
    if (!native_surface) {
        native_failed = true;
        return false;
    }
    bool has_room = b->reserved.buffer != NULL;
    if (has_room) {
        *native_surface = b->reserved;
        b->reserved = (surface_t) { 0 };
    } else {
        *native_surface = surface_alloc(FMT_RGBA16, b->packed.width, b->packed.height);
        has_room = native_surface->buffer && (!b->is_scan || ui_components_boxart_has_reserve(0));
    }
    native_file = has_room ? box_pack_open() : NULL;
    if (!native_file) {
        free_native_surface();
        native_failed = true;
        return false;
    }
    async_file_open(&native_async, native_file, box_pack_get_path());
    native_start = b->packed.offset;
    native_checksum = (box_pack_checksum_t) { 0 };
    return true;
}

static bool open_native_image (component_boxart_t *b) {
    if (b->is_packed) {
        return open_packed_image(b);
    }
    native_start = NATIVE_IMAGE_HEADER_SIZE;
    native_file = native_image_open_sidecar(b->path, NATIVE_SIDECAR, BOXART_WIDTH_MAX, BOXART_HEIGHT_MAX, &native_surface, &native_async);
    if (!native_file) {
        native_image_error_t err = native_image_get_last_error();
        native_failed = err == NATIVE_IMAGE_ERR_READ_HEADER_FAILED || err == NATIVE_IMAGE_ERR_BUFFER_ALLOC_FAILED;
        char *thumbnail = thumbnail_path(b->path);
        if (thumbnail) {
            native_file = native_image_open(thumbnail, BOXART_WIDTH_MAX, BOXART_HEIGHT_MAX, &native_surface, &native_async);
        }
        free(thumbnail);
    }
    return native_file != NULL;
}

/** The pixels are in uncached memory, where reading every word from the memory takes much longer. */
static void check_next_part (void) {
    size_t size = MIN(native_done - native_checked, CHECK_PART_SIZE);
    uint8_t *part = CachedAddr((uint8_t *)native_surface->buffer + native_checked);
    data_cache_hit_invalidate(part, ALIGN(size, 16));    // The surface ends with a whole cache line
    box_pack_add_to_checksum(&native_checksum, part, size);
    native_checked += size;
}

static background_read_state_t read_native_image (const component_boxart_t *b) {
    size_t size = native_surface->height * native_surface->stride;
    if (b->is_packed && native_checked < native_done) {
        check_next_part();
    }
    background_read_state_t state = BACKGROUND_READ_DONE;
    if (native_done < size) {
        size_t part = MIN(size - native_done, READ_PART_SIZE);
        native_reading = native_reading || async_file_read(&native_async, native_start + native_done,
            (uint8_t *)native_surface->buffer + native_done, part);
        state = native_reading ? async_file_poll(&native_async) : BACKGROUND_READ_RUNNING;
        if (state == BACKGROUND_READ_DONE) {
            native_done += part;
            native_reading = false;
        }
    }
    if (state == BACKGROUND_READ_DONE && (native_done < size || (b->is_packed && native_checked < size))) {
        return BACKGROUND_READ_RUNNING;
    }
    if (state != BACKGROUND_READ_RUNNING) {
        if (state != BACKGROUND_READ_DONE) {
            // Trying again doesn't help when the file is too short.
            native_failed = fseek(native_file, 0, SEEK_END) != 0 || ftell(native_file) >= (long)(native_start + size);
        }
        close_native_file();
    }
    if (state == BACKGROUND_READ_DONE && b->is_packed && native_checksum.sum != b->packed.checksum) {
        return BACKGROUND_READ_FAILED;      // The pack was not copied to its end
    }
    return state;
}

/**
 * @brief Load the next waiting image. Call it between frames, it reads the SD card.
 */
bool ui_components_boxart_has_room (void) {
    return load_queue_count < LOAD_QUEUE_SIZE;
}

void ui_components_boxart_poll (void) {
    if (decoding && !png_decoder_is_busy()) {
        decoding = false;   // Another view aborted the decoder, start again
    }
    if (decoding) {
        return;
    }
    if (load_queue_count == 0) {
        static int waited = 0;
        if (thumbnail_save_image && sound_allows_card_work(&waited)) {
            save_thumbnail();
        }
        return;
    }

    component_boxart_t *b = load_queue[0];

    if (native_file) {
        switch (read_native_image(b)) {
            case BACKGROUND_READ_RUNNING:
                return;
            case BACKGROUND_READ_DONE:
                finish_first(native_surface, PNG_OK);
                native_surface = NULL;
                return;
            default:
                free_native_surface();
        }
    } else {
        // The same image may have been queued twice.
        surface_t *cached = image_cache_get(b->path);
        if (cached) {
            b = finish_first(NULL, PNG_OK);
            b->image = cached;
            b->try_again = false;
            return;
        }
        if (!b->reserved.buffer && memory_left() < KEEP_FREE + PICTURE_BYTES) {
            finish_first(NULL, PNG_ERR_OUT_OF_MEM);
            return;
        }
        if (open_native_image(b)) {
            return;
        }
    }

    if (!b->is_packed && memory_left() < KEEP_FREE + PICTURE_BYTES + DECODER_BYTES) {
        finish_first(NULL, PNG_ERR_OUT_OF_MEM);
        return;
    }
    png_err_t err = b->is_packed ? PNG_ERR_BAD_FILE : png_decoder_start(b->path, BOXART_WIDTH_MAX, BOXART_HEIGHT_MAX, png_callback, NULL);
    if (err == PNG_OK) {
        decoding = true;
    } else if (err != PNG_ERR_BUSY) {
        finish_first(NULL, err);
    }
}

static void set_thumbnail_directory (const char *storage_prefix) {
    if (!thumbnail_directory) {
        path_t *path = path_init(storage_prefix, MENU_DIR_CACHE_THUMBS);
        thumbnail_directory = strdup(path_get(path));
        path_free(path);
    }
}

/**
 * Takes over `path`, which may be NULL. Returns NULL if there is no such image.
 *
 * @param places 1 to look for the PNG, 2 for its .nimg.
 * @param packed Where it is in the pack, or NULL.
 */
static component_boxart_t *start_loading (char *path, int places, const box_pack_entry_t *packed) {
    component_boxart_t *b = path ? calloc(1, sizeof(component_boxart_t)) : NULL;
    if (!b) {
        free(path);
        return NULL;
    }
    b->path = path;
    b->image = image_cache_get(path);
    if (b->image) {
        return b;
    }

    file_state_t state = (places & 1) ? file_get_state(path, NULL) : FILE_MISSING;
    bool exists = packed || state == FILE_FOUND || ((places & 2) && native_image_sidecar_exists(path, NATIVE_SIDECAR));
    if (!exists || load_queue_count == LOAD_QUEUE_SIZE) {
        try_later = try_later || exists || state == FILE_ERROR;
        free(path);
        free(b);
        return NULL;
    }

    if (packed) {
        b->is_packed = true;
        b->packed = *packed;
    }
    b->loading = true;
    load_queue[load_queue_count++] = b;
    return b;
}

component_boxart_t *ui_components_boxart_init_file (const char *storage_prefix, const char *game_path, int places) {
    const char *name = file_basename((char *)game_path);
    const char *ending = strrchr(name, '.');
    if (!ending) {
        return NULL;
    }
    set_thumbnail_directory(storage_prefix);
    try_later = false;

    char *path = NULL;
    int length = ending - game_path;
    if (places & BOXART_NEXT_TO_GAME) {
        component_boxart_t *b = asprintf(&path, "%.*s.png", length, game_path) < 0 ? NULL : start_loading(path, places, NULL);
        if (b) {
            return b;
        }
    }
    if (!(places & BOXART_IN_METADATA)) {
        return NULL;
    }

    char system[8];
    snprintf(system, sizeof(system), "%s", ending + 1);
    for (char *c = system; *c; c++) {
        *c = tolower((unsigned char)*c);
    }
    return asprintf(&path, "%s" MENU_DIR_METADATA "/%s/%.*s.png", storage_prefix, system, (int)(ending - name), name) < 0 ? NULL : start_loading(path, places >> 2, NULL);
}

enum { SEARCH_OWN, SEARCH_METADATA, SEARCH_OLD, SEARCH_PNG, SEARCH_NATIVE, SEARCH_PACK };

void ui_components_boxart_search_start (boxart_search_t *search, uint64_t check_code, const char *game_code, const char *rom_title, file_image_type_t image) {
    *search = (boxart_search_t) { .check_code = check_code, .image = image };
    memcpy(search->game_code, game_code, sizeof(search->game_code));
    snprintf(search->title, sizeof(search->title), "%s", rom_title ? rom_title : "");
}

void ui_components_boxart_search_cancel (boxart_search_t *search) {
    free(search->directory);
    search->directory = NULL;
}

/** The directory of this exact ROM, or what is known without the card. Returns false if there is no image. */
static bool search_own (boxart_search_t *search, const char *storage_prefix) {
    search->step = SEARCH_PNG;
    path_t *own = search->check_code ? rom_metadata_own_directory(storage_prefix, search->check_code) : NULL;
    if (own) {
        search->directory = strdup(path_get(own));
        path_free(own);
        return search->directory != NULL;
    }
    search->check_code = 0;
    if (search->game_code[1] == 'E' && search->game_code[2] == 'D') {
        search->directory = homebrew_directory(storage_prefix, search->title);
        return search->directory != NULL;
    }
    const cached_directory_t *known = find_cached_directory(search->game_code);
    if (known) {
        search->directory = known->directory[0] ? strdup(known->directory) : NULL;
        return search->directory != NULL;
    }
    search->step = SEARCH_METADATA;
    return true;
}

/** The directory for the game code. Returns false if there is none. */
static bool search_code (boxart_search_t *search, const char *storage_prefix) {
    bool is_old = search->step == SEARCH_OLD;
    search->directory = find_directory(storage_prefix, is_old ? OLD_BOXART_DIRECTORY : MENU_DIR_METADATA, search->game_code, &search->failed);
    if (!search->directory && !is_old) {
        search->step = SEARCH_OLD;
        return true;
    }
    if (!search->failed) {
        cache_directory(search->game_code, search->directory);
    }
    try_later = search->failed && !search->directory;
    search->step = SEARCH_PNG;
    return search->directory != NULL;
}

/** The sharper front in the pack is of the original, and this ROM has another one. */
static bool has_own_front (const char *directory) {
    char path[128];
    snprintf(path, sizeof(path), "%s/%s", directory, image_file_name(IMAGE_BOXART_FRONT));
    return native_image_sidecar_exists(path, NATIVE_SIDECAR) || file_get_state(path, NULL) != FILE_MISSING;
}

bool ui_components_boxart_search_continue (boxart_search_t *search, const char *storage_prefix, component_boxart_t **boxart) {
    *boxart = NULL;
    if (search->step == SEARCH_OWN) {
        set_thumbnail_directory(storage_prefix);
        try_later = false;
        return search_own(search, storage_prefix);
    }
    if (search->step < SEARCH_PNG) {
        return search_code(search, storage_prefix);
    }

    // They are only in the pack. Other files on the card come before those in the pack.
    bool is_scan = search->image >= IMAGE_BOX_FRONT && search->image <= IMAGE_BOX_RIGHT;
    int step = is_scan ? SEARCH_PACK : search->step;
    if (step != SEARCH_NATIVE) {
        try_later = false;
    }
    char *path = NULL;
    if (asprintf(&path, "%s/%s", search->directory, image_file_name(search->image)) < 0) {
        path = NULL;
    }
    if (step == SEARCH_PACK) {
        box_pack_entry_t packed;
        file_state_t state = ui_components_boxart_find_packed(storage_prefix, search->directory, search->image, &packed);
        try_later = state == FILE_ERROR;
        if (state == FILE_FOUND) {
            *boxart = start_loading(path, 0, &packed);
        } else {
            free(path);
        }
        if (*boxart) {
            (*boxart)->is_scan = is_scan;
        }
    } else {
        *boxart = start_loading(path, step == SEARCH_NATIVE ? 2 : 1, NULL);
    }

    bool is_last = step == SEARCH_PACK || (step == SEARCH_NATIVE && (try_later || get_packed_picture(search->image) < 0));
    if (is_last && !*boxart && !try_later && search->check_code
        && !(search->image == IMAGE_BOX_FRONT && has_own_front(search->directory))) {
        // The directory of one exact ROM can have only texts, or some of the images.
        ui_components_boxart_search_cancel(search);
        search->check_code = 0;
        search->step = SEARCH_OWN;
        return true;
    }
    if (*boxart || is_last) {
        ui_components_boxart_search_cancel(search);
        return false;
    }
    search->step = step + 1;
    return true;
}

/**
 * @brief Find the image of a game and start loading it.
 *
 * @param storage_prefix The storage prefix (e.g., SD card root).
 * @param check_code Check code of the ROM, for one with its own directory. 0 for a disk.
 * @param game_code The 4-character game code.
 * @param rom_title Title of the ROM, only used for homebrew (may be NULL).
 * @param current_image_view Which image to show.
 * @return The component, or NULL when there is no such image.
 */
component_boxart_t *ui_components_boxart_init (const char *storage_prefix, uint64_t check_code, const char *game_code, const char *rom_title, file_image_type_t current_image_view) {
    boxart_search_t search;
    component_boxart_t *boxart;
    ui_components_boxart_search_start(&search, check_code, game_code, rom_title, current_image_view);
    while (ui_components_boxart_search_continue(&search, storage_prefix, &boxart));
    return boxart;
}

/**
 * @brief Free the boxart component and its resources.
 *
 * @param b Pointer to the boxart component.
 */
void ui_components_boxart_free (component_boxart_t *b) {
    if (!b) {
        return;
    }

    if (b->loading) {
        int i = 0;
        while (load_queue[i] != b) {
            i++;
        }
        if (i == 0 && decoding) {
            decoding = false;
            png_decoder_abort();
        }
        if (i == 0 && native_file) {
            close_native_file();
            free_native_surface();
        }
        native_failed = native_failed && i > 0;
        load_queue_count--;
        memmove(&load_queue[i], &load_queue[i + 1], (load_queue_count - i) * sizeof(load_queue[0]));
    }

    image_release(b->image);
    surface_free(&b->reserved);
    free(b->path);
    free(b);
}

component_rect_t ui_components_boxart_get_cover_area (const surface_t *cover) {
    component_rect_t area = { BOXART_X, BOXART_Y, BOXART_WIDTH_MAX, BOXART_HEIGHT_MAX };
    if (cover->width > cover->height) {
        area.height = (cover->height * BOXART_WIDTH_MAX) / cover->width;
    } else {
        area.x = BOXART_X_JP;
        area.y = BOXART_Y_JP;
        area.width = (cover->width * BOXART_HEIGHT_MAX) / cover->height;
    }
    return area;
}

/**
 * @brief Draw the boxart image or a loading placeholder.
 *
 * @param b Pointer to the boxart component.
 */
void ui_components_boxart_get_area (const component_boxart_t *b, int *x, int *y, int *width, int *height) {
    *x = BOXART_X;
    *y = BOXART_Y;
    *width = BOXART_WIDTH;
    *height = BOXART_HEIGHT;
    if (!b || !b->image) {
        return;
    }
    if (b->image->height == BOXART_HEIGHT_MAX) {
        *x = BOXART_X_JP;
        *y = BOXART_Y_JP;
    } else if (b->image->width == BOXART_WIDTH_DD && b->image->height == BOXART_HEIGHT_DD) {
        *x = BOXART_X_DD;
        *y = BOXART_Y_DD;
    }
    *width = b->image->width;
    *height = b->image->height;
}

void ui_components_boxart_draw (component_boxart_t *b) {
    if (!b || !b->image) {
        ui_components_box_draw(
            BOXART_X,
            BOXART_Y,
            BOXART_X + BOXART_WIDTH,
            BOXART_Y + BOXART_HEIGHT,
            BOXART_LOADING_COLOR
        );
        return;
    }

    int x, y, width, height;
    ui_components_boxart_get_area(b, &x, &y, &width, &height);

    canvas_image(b->image, x, y, NULL);
}
