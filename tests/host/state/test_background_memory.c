// The user's background picture: who has its memory, and that it always comes back with Classic.
#include <unistd.h>

#include "host.h"
#include "libdragon.h"
#include "menu/damage.h"
#include "menu/own_background.h"

/* The component is built without its drawing. */
#define LOOK_H__
#define UI_COMPONENTS_H__
#define MENU_NATIVE_IMAGE_H__
#define PNG_DECODER_H__
#define SOUND_H__
#define UI_CLOCK_H__
#define MEMORY_H__
#define UTILS_FS_H__
#define COMPONENTS_CONSTANTS_H__
#define UI_CLOCK_RATE                   (30)
#define DISPLAY_WIDTH                   (64)
#define DISPLAY_HEIGHT                  (48)
#define DISPLAY_CENTER_X                (DISPLAY_WIDTH / 2)
#define DISPLAY_CENTER_Y                (DISPLAY_HEIGHT / 2)
#define NATIVE_IMAGE_HEADER_SIZE        (16)
#define BACKGROUND_EMPTY_COLOR          RGBA32(0, 0, 0, 255)
#define BACKGROUND_OVERLAY_COLOR        RGBA32(0, 0, 0, 160)
#define RGBA32(...)                     ((color_t) { __VA_ARGS__ })
#define assertf(...)                    ((void)0)
#define rdpq_attach(...)                ((void)0)
#define rdpq_detach()                   ((void)0)
#define rdpq_mode_push()                ((void)0)
#define rdpq_mode_pop()                 ((void)0)
#define rdpq_mode_combiner(...)         ((void)0)
#define rdpq_mode_blender(...)          ((void)0)
#define rdpq_set_mode_standard()        ((void)0)
#define rdpq_set_mode_fill(...)         ((void)0)
#define rdpq_set_prim_color(...)        ((void)0)
#define rdpq_set_fill_color(...)        ((void)0)
#define rdpq_fill_rectangle(...)        ((void)0)
#define canvas_fill(...)                ((void)0)
#define canvas_custom(area, draw, ...)  ((void)(draw))
#define canvas_image(...)               ((void)0)
#define look_draw_background()          ((void)0)
#define sound_poll_if_low()             (polls++)
#define sound_allows_card_work(waited)  (true)
#define is_memory_expanded()            (true)
#define file_get_size(path)             ((int64_t)99)

typedef struct { uint8_t r, g, b, a; } color_t;
typedef struct { float avg_l, avg_r, peak_l, peak_r; } sound_bgm_meter_t;
typedef enum { UI_BACKGROUND_VISUALIZER_BARS, UI_BACKGROUND_VISUALIZER_PULSE_WASH, UI_BACKGROUND_VISUALIZER_SUNBURST, UI_BACKGROUND_VISUALIZER_OSCILLOSCOPE } ui_background_visualizer_style_t;
typedef enum { BACKGROUND_READ_IDLE, BACKGROUND_READ_RUNNING, BACKGROUND_READ_DONE, BACKGROUND_READ_FAILED } background_read_state_t;
typedef struct { FILE *file; long offset; void *out; size_t size; } async_file_t;

static int polls, pictures, forgotten, rooms;
static uint32_t ticks = 1000;
static int most_pictures = 9;
static bool look, has_memory = true, room_helps, room_is_made, read_fails;

static bool sound_bgm_meter_get (sound_bgm_meter_t *meter) { return false; }
static uint32_t ui_clock_ticks (void) { return ticks; }
static float ui_clock_elapsed (void) { return 1; }
static size_t memory_free = 4 << 20;
static size_t memory_left (void) { return memory_free; }

typedef enum { PNG_OK, PNG_ERR_OUT_OF_MEM } png_err_t;
typedef void png_callback_t (png_err_t err, surface_t *decoded_image, void *callback_data);
static bool decodes;
static png_err_t png_decoder_start (char *path, int max_width, int max_height, png_callback_t *callback, void *callback_data) {
    decodes = true;
    return PNG_OK;
}
static void png_decoder_abort (void) { decodes = false; }
static bool look_is_active (void) { return look; }
static bool look_has_made_room (void) { return room_is_made; }
static bool look_make_room (void) {
    rooms++;
    room_is_made = true;
    has_memory = has_memory || room_helps;
    return true;
}
static void look_made_room (void) { room_is_made = false; }
static void rspq_wait (void) {}
static void canvas_forget (void) { forgotten++; }
static surface_t canvas_alloc_picture (uint32_t width, uint32_t height) {
    surface_t picture = { .width = width, .height = height, .stride = width * 2 };
    picture.buffer = has_memory && pictures < most_pictures ? malloc(width * height * 2) : NULL;
    pictures += picture.buffer != NULL;
    return picture;
}
static void canvas_free_picture (surface_t *picture) {
    pictures -= picture->buffer != NULL;
    free(picture->buffer);
}
uint64_t get_ticks_us (void) { return 0; }
static bool file_is_missing (const char *path) { return access(path, F_OK) != 0; }
static bool file_delete (const char *path) { return remove(path) == 0; }
static bool file_recreate (const char *path) { return true; }

static void async_file_open (async_file_t *async, FILE *file, const char *path) { async->file = file; }
static bool async_file_read (async_file_t *async, uint32_t offset, void *out, uint32_t size) {
    async->offset = offset;
    async->out = out;
    async->size = size;
    return true;
}
static background_read_state_t async_file_poll (async_file_t *async) {
    return !read_fails && fseek(async->file, async->offset, SEEK_SET) == 0 && fread(async->out, async->size, 1, async->file) == 1
        ? BACKGROUND_READ_DONE : BACKGROUND_READ_FAILED;
}
static void async_file_cancel (async_file_t *async) {}

bool own_background_recover (const char *file, const char *folder) { return true; }
bool own_background_move (const char *file, const char *folder) { return true; }
void own_background_new_path (const char *file, char path[256]) { snprintf(path, 256, "%s.new", file); }
bool own_background_swap (const char *file, const char *folder, bool keep, bool (*save_name) (void *arg, bool is_new), void *arg) {
    char path[256];
    own_background_new_path(file, path);
    return rename(path, file) == 0;
}

bool ui_components_background_load_temporary_cached (const char *path);
void ui_components_background_reload_cache (void);

static char *native_image_make_sidecar_path (const char *path, const char *extension) {
    char *name = NULL;
    CHECK(asprintf(&name, "%s%s", path, extension) > 0);
    return name;
}
static FILE *native_image_open_header (const char *path, int max_width, int max_height, int *width, int *height, async_file_t *async) {
    uint32_t header[4];
    FILE *file = fopen(path, "rb");
    if (file && (fread(header, sizeof(header), 1, file) != 1 || header[0] != 1)) {
        fclose(file);
        file = NULL;
    }
    *width = file ? header[1] : 0;
    *height = file ? header[2] : 0;
    return file;
}
static FILE *native_image_open (const char *path, int max_width, int max_height, surface_t **image, async_file_t *async);

#include "menu/ui_components/background.c"

static FILE *native_image_open (const char *path, int max_width, int max_height, surface_t **image, async_file_t *async) {
    surface_t picture = canvas_alloc_picture(DISPLAY_WIDTH, DISPLAY_HEIGHT);
    if (!picture.buffer) {
        return NULL;
    }
    *image = malloc(sizeof(surface_t));
    **image = picture;
    async->file = fopen(path, "rb");
    return async->file;
}

/** A picture of the color 9, without its last bytes */
static void write_native (const char *path, uint32_t magic, int missing) {
    FILE *file = fopen(path, "wb");
    fwrite(&(uint32_t[]) { magic, DISPLAY_WIDTH, DISPLAY_HEIGHT, 0 }, NATIVE_IMAGE_HEADER_SIZE, 1, file);
    for (int i = 0; i < (DISPLAY_WIDTH * DISPLAY_HEIGHT) - (missing / 2); i++) {
        fwrite(&(uint16_t) { 9 }, 2, 1, file);
    }
    fclose(file);
}

#define OWN "own.data"

static surface_t *make_picture (uint16_t color) {
    surface_t *image = malloc(sizeof(surface_t));
    *image = canvas_alloc_picture(DISPLAY_WIDTH, DISPLAY_HEIGHT);
    for (int i = 0; i < DISPLAY_WIDTH * DISPLAY_HEIGHT; i++) {
        ((uint16_t *)image->buffer)[i] = color;
    }
    return image;
}

/** As look_use() does it */
static void use_look (bool is_look) {
    bool had_look = look;
    look = is_look;
    if (look) {
        ui_components_background_keep_a_moment();
    } else if (had_look) {
        ui_components_background_restore();
    }
}

static void pass (int frames) {
    for (int i = 0; i < frames; i++) {
        ticks++;
        ui_components_background_poll();
    }
}

static bool shows (uint16_t color) {
    return background->image && background->image_is_main && *(uint16_t *)background->image->buffer == color;
}

static bool shows_temporary (void) {
    return background->image && !background->image_is_main && ui_components_background_is_temporary() && *(uint16_t *)background->image->buffer == 9;
}

int main (void) {
    write_native("playlist.nimg", 1, 0);

    // Without a picture, nothing happens in any look.
    ui_components_background_init(OWN, "pictures", true);
    use_look(true);
    pass(RELEASE_TICKS + 1);
    use_look(false);
    CHECK(pictures == 0 && rooms == 0 && forgotten == 0 && !ui_components_background_exists());

    ui_components_background_replace_image_temporary(make_picture(7));
    CHECK(ui_components_background_is_temporary());
    ui_components_background_keep(false, NULL, NULL);
    ui_components_background_finish_save();
    CHECK(shows(7) && !ui_components_background_is_temporary() && ui_components_background_exists());

    // Someone tries the looks, and goes back at once.
    polls = 0;
    use_look(true);
    pass(RELEASE_TICKS - 1);
    CHECK(pictures == 1);
    use_look(true);
    pass(RELEASE_TICKS - 1);
    use_look(false);
    CHECK(pictures == 1 && polls == 0 && shows(7));

    for (int i = 0; i < 200; i++) {
        use_look(true);
        pass(RELEASE_TICKS);
        CHECK(pictures == 0 && !background->image);
        use_look(false);
        CHECK(pictures == 1 && shows(7));
    }
    CHECK(rooms == 0);

    // While a look is active, nobody loads it, also not at the start.
    use_look(true);
    pass(RELEASE_TICKS);
    ui_components_background_reload_cache();
    pass(1);
    CHECK(pictures == 0 && !background->io.file);
    ui_components_background_free();
    ui_components_background_init(OWN, "pictures", true);
    CHECK(pictures == 0 && ui_components_background_exists());

    // A new one, chosen in a look: it goes once it is saved.
    ui_components_background_replace_image_temporary(make_picture(8));
    ui_components_background_keep(false, NULL, NULL);
    pass(1);
    CHECK(!ui_components_background_is_saving() && !ui_components_background_save_failed() && pictures == 0);
    use_look(false);
    CHECK(shows(8));

    // A playlist's picture, with the user's own behind it. After a look it is there alone.
    CHECK(ui_components_background_load_temporary_cached("playlist"));
    pass(1);
    CHECK(pictures == 2 && shows_temporary());
    use_look(true);
    pass(RELEASE_TICKS);
    CHECK(pictures == 0);
    use_look(false);
    CHECK(pictures == 1 && shows_temporary());
    most_pictures = 1;      // There is room for one only
    ui_components_background_reload_cache();
    pass(1);
    CHECK(pictures == 1 && shows(8));
    most_pictures = 9;

    // The playlist is opened in a look.
    use_look(true);
    pass(RELEASE_TICKS);
    CHECK(ui_components_background_load_temporary_cached("playlist"));
    pass(1);
    CHECK(pictures == 0);
    use_look(false);
    CHECK(pictures == 1 && shows_temporary());
    use_look(true);
    pass(RELEASE_TICKS);
    ui_components_background_reload_cache();       // Closed in a look
    use_look(false);
    CHECK(shows(8));

    // Its picture has to be decoded first, also in a look. After that there is a copy, and it goes.
    use_look(true);
    pass(RELEASE_TICKS);
    CHECK(!ui_components_background_load_temporary_cached("only.png"));
    CHECK(!ui_components_background_is_temporary());
    ui_components_background_replace_image_temporary(make_picture(10));
    ui_components_background_save_temporary_cache("only.png");
    pass(1);
    CHECK(pictures == 0 && ui_components_background_is_temporary());
    CHECK(ui_components_background_load_temporary_cached("only.png"));
    use_look(false);
    CHECK(pictures == 1 && ui_components_background_is_temporary() && *(uint16_t *)background->image->buffer == 10);

    // In a look, a PNG is only decoded if enough memory stays free. Classic always tries it.
    for (int i = 0; i < 4; i++) {
        look = i & 1;
        memory_free = FREE_MEMORY_MIN - (i < 2);
        bool is_refused = i == 1;
        CHECK(ui_components_background_decode("only.png", NULL) == (is_refused ? PNG_ERR_OUT_OF_MEM : PNG_OK));
        CHECK(decodes == !is_refused);
    }
    memory_free = 4 << 20;
    look = false;

    // The file next to it is damaged. In a look and in Classic it is as if there was none.
    for (int i = 0; i < 2; i++) {
        write_native("damaged.png.nimg", i, i == 1 ? 2 : 0);
        use_look(true);
        pass(RELEASE_TICKS);
        CHECK(!ui_components_background_load_temporary_cached("damaged.png"));
        CHECK(!ui_components_background_load_temporary_cached("damaged.png.nimg"));
        ui_components_background_replace_image_temporary(make_picture(11));
        ui_components_background_save_temporary_cache("damaged.png");
        pass(1);
        CHECK(ui_components_background_load_temporary_cached("damaged.png"));
        use_look(false);
        CHECK(pictures == 1 && ui_components_background_is_temporary() && *(uint16_t *)background->image->buffer == 11);
        char *made = make_variant_cache_path(OWN, "damaged.png");
        CHECK(remove(made) == 0);
        free(made);
        use_look(true);
        pass(RELEASE_TICKS);
    }
    CHECK(ui_components_background_load_temporary_cached("only.png"));
    use_look(false);

    // The copy is gone: the user's own comes, and nothing else is given up for it. The browser then decodes it again.
    use_look(true);
    pass(RELEASE_TICKS);
    char *copy = make_variant_cache_path(OWN, "only.png");
    CHECK(remove(copy) == 0);
    free(copy);
    rooms = 0;
    use_look(false);
    CHECK(shows(8) && !ui_components_background_is_temporary() && rooms == 0 && !room_is_made);

    // Nor for the user's own if it is missing or damaged
    for (int i = 0; i < 2; i++) {
        use_look(true);
        pass(RELEASE_TICKS);
        CHECK(rename(OWN, "away.data") == 0);
        if (i == 1) {
            FILE *damaged = fopen(OWN, "wb");
            fputs("damaged", damaged);
            fclose(damaged);
        }
        use_look(false);
        CHECK(pictures == 0 && rooms == 0 && !room_is_made && ui_components_background_exists());
        remove(OWN);
        CHECK(rename("away.data", OWN) == 0);
    }
    use_look(true);
    use_look(false);
    CHECK(shows(8));

    // Too little memory: first the covers go. If that isn't enough, there is no picture, but the choice stays.
    for (room_helps = true;; room_helps = false) {
        use_look(true);
        pass(RELEASE_TICKS);
        has_memory = false;
        rooms = 0;
        use_look(false);
        CHECK(rooms == 1 && !room_is_made && pictures == (room_helps ? 1 : 0) && ui_components_background_exists());
        if (!room_helps) {
            break;
        }
    }
    has_memory = true;
    use_look(true);
    use_look(false);
    CHECK(shows(8));

    // The card fails.
    use_look(true);
    pass(RELEASE_TICKS);
    read_fails = true;
    use_look(false);
    CHECK(pictures == 0 && !background->io.file && ui_components_background_exists() && !file_is_missing(OWN));
    read_fails = false;
    use_look(true);
    use_look(false);
    CHECK(shows(8));

    // A safe start never reads it.
    ui_components_background_free();
    ui_components_background_init(OWN, "pictures", false);
    look = true;
    use_look(false);
    CHECK(pictures == 0 && ui_components_background_exists());
    ui_components_background_free();
    CHECK(pictures == 0);
    return 0;
}
