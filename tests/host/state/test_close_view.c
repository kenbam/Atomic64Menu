#include <math.h>

#include "host.h"
#include "libdragon.h"
#include "menu/box_scans.h"
#include "menu/manual_file.h"

/* The view is built with a model that has a front, a back and a top, and a screen that has only what it uses. */
#define GAME_MODEL_H__
#define LOOK_H__
#define DISPLAY_WIDTH   (640)
#define DISPLAY_HEIGHT  (480)

typedef struct { float x, y, z; } vec3_t;
typedef struct { float rotation[3][3]; vec3_t position; float scale; } pose_t;
typedef struct { int width, height; } picture_t;
typedef struct { const char *storage_prefix; } menu_t;
typedef struct { int number; } game_model_t;
typedef struct { vec3_t right, down, normal; float width, height, whole_width, whole_height, up, border_x, border_y, corner_x, corner_y, distance; const picture_t *image; int bar; } game_model_side_t;
typedef enum { GAME_MODEL_BOX, GAME_MODEL_CARTRIDGE, GAME_MODEL_DISK } game_model_kind_t;
typedef enum { GAME_MODEL_FRONT, GAME_MODEL_RIGHT, GAME_MODEL_BACK, GAME_MODEL_LEFT, GAME_MODEL_TOP, GAME_MODEL_SIDES } game_model_place_t;
typedef struct { int s0, t0, width, height; float scale_x, scale_y; bool filtering; } blit_t;
enum { TILE0, TILE4 = 4 };
#define rdpq_blitparms_t                blit_t
#define rdpq_tileparms_t                struct { int palette; }
#define PhysicalAddr(pixels)            (pixels)
#define rdpq_mode_tlut(...)             ((void)0)
#define rdpq_mode_filter(...)           ((void)0)
#define rdpq_set_mode_standard()        ((void)0)
#define rdpq_set_tile(tile, format, address, pitch, ...) ((void)(address))
#define rdpq_set_tile_size(...)         ((void)0)
#define rdpq_load_tile(...)             ((void)0)
#define rdpq_tex_upload_tlut(colors, ...) ((void)(colors))
#define rdpq_set_texture_image_raw(...) ((void)0)
#define rdpq_texture_rectangle_scaled(tile, x0, y0, x1, y1, ...) (scan_parts++, top_left = y0 < scan_top ? x0 : top_left, scan_top = fminf(scan_top, y0), scan_left = fminf(scan_left, x0), scan_right = fmaxf(scan_right, x1))

static bool room_is_made;
static int rooms_back;
static bool look_has_made_room (void) { return room_is_made; }
static void look_made_room (void) {
    room_is_made = false;
    rooms_back++;
}

static int scan_parts;
static float scan_left, scan_right, scan_top, top_left;
static blit_t small;
static int smalls;
static void rdpq_tex_blit (const picture_t *image, float x, float y, const blit_t *p) {
    CHECK(x > -p->scale_x && y > -p->scale_y && p->s0 >= 0 && p->s0 + p->width <= image->width && p->t0 >= 0 && p->t0 + p->height <= image->height);
    CHECK(p->filtering);        // Without it, the picture has seams
    small = *p;
    smalls++;
}

static float scene3d_get_scale (float pixels) { return pixels / 240.0f; }
static void scene3d_face (pose_t *pose, vec3_t right, vec3_t down, vec3_t normal) {
    pose->rotation[2][0] = normal.x;
    pose->rotation[2][1] = normal.y;
    pose->rotation[2][2] = normal.z;
}

static const picture_t image = { 320, 220 };
static bool has_front_scan = true;
static bool game_model_get_side (game_model_t *model, game_model_kind_t kind, game_model_place_t place, game_model_side_t *side) {
    static const vec3_t normals[] = { [GAME_MODEL_FRONT] = { 0, 0, 1 }, [GAME_MODEL_BACK] = { 0, 0, -1 }, [GAME_MODEL_TOP] = { 0, 1, 0 } };
    if (place == GAME_MODEL_LEFT || place == GAME_MODEL_RIGHT || (kind != GAME_MODEL_BOX && place != GAME_MODEL_FRONT)) {
        return false;
    }
    *side = (game_model_side_t) { .normal = normals[place], .width = 1.5f, .height = place == GAME_MODEL_TOP ? 0.2f : 1.1f,
        .image = kind == GAME_MODEL_BOX ? &image : NULL };
    side->whole_width = side->width;
    side->whole_height = side->height;
    if (kind == GAME_MODEL_CARTRIDGE) {
        side->width = 0.8f;
        side->height = 0.88f;
        side->up = 0.1f;
        side->border_x = side->border_y = 0.03f;
        side->corner_x = 0.1f;
        side->corner_y = 0.02f;
    }
    return true;
}
static const char *game_model_get_label (const game_model_t *model) { return "folder"; }
static bool game_model_has_made_room (const game_model_t *model) { return false; }
static const char *game_model_get_scans (const game_model_t *model, bool *has_front) { *has_front = has_front_scan; return "folder"; }

static bool in_pack = true, is_loaded = true, is_open, is_looking, is_damaged;
static int open_frames = 5, frames_left;
static int page_width = 672;
static manual_picture_t whole = { .width = 576, .height = 422 }, page;
static uint8_t pixels[64 * 1024];
static box_scans_kind_t open_kind;
bool box_scans_open (const char *prefix, box_scans_kind_t kind, const char *directory) {
    CHECK(!is_open);
    CHECK(!is_looking);
    open_kind = kind;
    frames_left = open_frames;
    return is_looking = in_pack;
}
box_scans_state_t box_scans_poll (void) {
    CHECK(is_looking && !is_open);
    if (frames_left-- > 0) {
        return BOX_SCANS_GOES_ON;
    }
    is_looking = false;
    is_open = !is_damaged;
    return is_open ? BOX_SCANS_OPEN : BOX_SCANS_FAILED;
}
void box_scans_cancel (void) { CHECK(is_looking); is_looking = false; }
int manual_file_count (void) { return open_kind == BOX_SCANS_BOX ? 2 : 1; }
void manual_file_close (void) { CHECK(is_open); is_open = false; }
const manual_picture_t *manual_file_get (int sheet, manual_part_t part) {
    CHECK(is_open && sheet < manual_file_count());
    page = (manual_picture_t) { .width = page_width, .height = page_width * 1.1f / 1.5f };
    return part == MANUAL_SHEET ? &whole : &page;
}
void manual_cache_clear (void) {}
int manual_cache_band_height (const manual_picture_t *picture) { return BLOCK_IMAGE_SIZE; }
void manual_cache_begin (void) {}
void manual_cache_draw_again (void) {}

#include "menu/manual_cache.h"
bool manual_cache_want (int sheet, manual_part_t part, int first, int last, manual_want_t want) {
    CHECK(first >= 0 && first <= last && last < manual_file_get(sheet, part)->height);
    return is_loaded;
}
manual_cache_state_t manual_cache_poll (void) { return MANUAL_CACHE_OK; }
void *manual_cache_get (int sheet, manual_part_t part, int band, uint32_t *serial) { return is_loaded ? pixels : NULL; }

#include "menu/block_image.c"
#include "menu/close_view.c"

static menu_t the_menu = { "" };
static game_model_t the_model;
static const pose_t to_front = { .rotation = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0.2f, 0.9f } }, .scale = 1.0f };

static bool covers;
static void draw (void) {
    covers = close_view_begin();
    close_view_draw();
}

static void wait (int frames) {
    for (int i = 0; i < frames; i++) {
        CHECK(!close_view_update(0.017f, 0, 0));
        smalls = scan_parts = 0;
        scan_left = scan_top = 1000.0f;
        scan_right = 0.0f;
        draw();
        close_view_poll();
    }
}

static void start (void) {
    close_view_open(&the_menu, &the_model);
    CHECK(!close_view_is_wanted() && !close_view_move(-1, GAME_MODEL_BOX, &to_front));
    CHECK(close_view_move(1, GAME_MODEL_BOX, &to_front) && place == GAME_MODEL_FRONT);
    wait(60);
}

int main (void) {
    // The whole side, then as close as the scan allows
    start();
    CHECK(width == 576.0f && close_view_get_amount() == 1.0f && scan_parts > 0 && smalls == 0 && scan_right <= 608.0f);
    CHECK(close_view_has_closer() && close_view_move(1, GAME_MODEL_BOX, &to_front));
    wait(60);
    CHECK(width == 1008.0f && !close_view_has_closer() && !close_view_move(1, GAME_MODEL_BOX, &to_front) && close_view_can_move());

    // Reading on goes down, to the right, and to the back, where it starts again
    int parts = 0;
    for (; place == GAME_MODEL_FRONT; parts++) {
        CHECK(parts < 10 && close_view_read_on());
        wait(120);
    }
    CHECK(parts == 4 && place == GAME_MODEL_BACK && width == 1008.0f);
    CHECK(center_x * width == 288.0f && fabsf((center_y * get_height()) - 216.0f) < 0.1f);

    // It stops where the edge is still on a TV
    for (int i = 0; i < 200; i++) {
        close_view_update(0.017f, 1.0f, -1.0f);
        draw();
    }
    CHECK(fabsf(((1.0f - center_x) * width) - 288.0f) < 0.1f);

    // The top has no scan, so it has one step
    CHECK(close_view_turn(1) && !close_view_turn(1));
    wait(120);
    CHECK(place == GAME_MODEL_TOP && width == 576.0f && !close_view_can_move() && !close_view_has_closer() && smalls == 1 && scan_parts == 0);
    // The step is the same again on the next side with a scan
    CHECK(close_view_turn(1));
    wait(120);
    CHECK(place == GAME_MODEL_FRONT && width == 1008.0f);
    CHECK(close_view_turn(-1));
    wait(120);
    CHECK(place == GAME_MODEL_TOP);

    // On the whole side the stick turns, once for each push
    int turns = 0;
    for (int i = 0; i < 20; i++) {
        turns += close_view_update(0.017f, 1.0f, 0);
    }
    CHECK(turns == 1);

    close_view_leave();
    wait(60);
    CHECK(close_view_get_amount() == 0.0f && !covers && is_open);
    close_view_close();
    CHECK(!is_open && rooms_back == 0);

    // The scans needed the memory of the look. It comes back once, from here or from the one that takes over.
    start();
    room_is_made = true;
    close_view_close();
    CHECK(rooms_back == 1);
    start();
    room_is_made = true;
    close_view_leave();
    CHECK(close_view_free_scans() && !is_open && room_is_made && close_view_get_amount() > 0.0f);
    wait(60);
    CHECK(!close_view_free_scans());
    close_view_close();
    CHECK(rooms_back == 1 && room_is_made);

    // The same while the next scans are still looked for, and when they are damaged
    for (int i = 0; i < 3; i++) {
        rooms_back = 0;
        start();
        room_is_made = true;
        close_view_leave();
        wait(60);
        is_damaged = i == 2;
        CHECK(close_view_move(1, GAME_MODEL_CARTRIDGE, &to_front) && is_looking && !is_open && room_is_made && !close_view_has_closer());
        if (i == 0) {
            CHECK(close_view_free_scans() && !is_looking && rooms_back == 0);
            close_view_close();
            CHECK(rooms_back == 0 && room_is_made);
            room_is_made = false;
        } else if (i == 1) {
            close_view_close();
            CHECK(!is_looking && rooms_back == 1);
        } else {
            wait(60);
            CHECK(!is_looking && !is_open && rooms_back == 1 && !close_view_has_closer());
            close_view_close();
            CHECK(rooms_back == 1);
        }
    }
    is_damaged = false;

    // Until the scan is there, the small image is. A large scan has a step between.
    is_loaded = false;
    page_width = 1024;
    start();
    CHECK(smalls == 1 && scan_parts == 0);
    CHECK(close_view_move(1, GAME_MODEL_BOX, &to_front));
    wait(60);
    CHECK(width == 1024.0f && smalls == 1 && close_view_move(1, GAME_MODEL_BOX, &to_front));
    wait(60);
    CHECK(width == 1536.0f && small.width < 160);
    CHECK(close_view_move(-1, GAME_MODEL_BOX, &to_front));
    close_view_leave();     // From far in, all the way out
    wait(100);
    CHECK(close_view_get_amount() == 0.0f);
    close_view_close();

    // Without the pack, or for a ROM with another front, only the whole side
    has_front_scan = false;
    start();
    CHECK(!close_view_has_closer() && smalls == 1);
    close_view_close();
    in_pack = false;
    start();
    CHECK(!close_view_has_closer() && close_view_has_sides());
    close_view_close();

    // A cartridge without a scan stays in 3D
    close_view_open(&the_menu, &the_model);
    CHECK(close_view_move(1, GAME_MODEL_CARTRIDGE, &to_front));
    wait(60);
    CHECK(!covers && scan_parts == 0 && !close_view_has_closer() && !close_view_has_sides() && !close_view_turn(1) && !close_view_read_on());
    close_view_close();

    // With one, the label is on it, without its border. The scan of the box makes way for it.
    in_pack = is_loaded = true;
    page_width = 944;
    close_view_open(&the_menu, &the_model);
    CHECK(close_view_move(1, GAME_MODEL_BOX, &to_front));
    close_view_leave();
    wait(60);
    room_is_made = true;
    CHECK(close_view_move(1, GAME_MODEL_CARTRIDGE, &to_front) && open_kind == BOX_SCANS_LABEL && is_looking && room_is_made);
    wait(60);
    CHECK(is_open && room_is_made);
    float whole = 576.0f * 0.8f / 1.5f;
    CHECK(fabsf(width - whole) < 0.01f && !covers && scan_parts > 0 && !close_view_has_sides());
    CHECK(scan_left > 320.0f - (whole / 2) + 5.0f && scan_right < 320.0f + (whole / 2) - 5.0f);
    CHECK(top_left > scan_left + (whole * 0.1f / 0.8f) - 2.0f);     // Its upper corners would be over the round top
    pose_t pose = close_view_get_pose(&to_front);
    CHECK(fabsf(pose.position.y + (0.1f * pose.scale)) < 0.01f);

    // Close to it, there is nothing else on the screen, and a TV never cuts more than the border.
    CHECK(close_view_move(1, GAME_MODEL_CARTRIDGE, &to_front));
    wait(60);
    CHECK(width == 944.0f && covers && scan_left <= 0.0f && scan_right >= 640.0f);
    CHECK(fabsf((center_x * width) - 288.0f - (944.0f * 0.03f / 0.8f)) < 0.1f);
    is_loaded = false;
    wait(1);
    CHECK(!covers && !close_view_covers_label());
    is_loaded = true;
    wait(1);
    CHECK(close_view_covers_label());
    for (parts = 0; close_view_read_on(); parts++) {
        CHECK(parts < 10);
        wait(120);
    }
    CHECK(parts > 0 && place == GAME_MODEL_FRONT);

    // On the way out, the small scan takes over before the large one gets too slow
    CHECK(close_view_move(-1, GAME_MODEL_CARTRIDGE, &to_front) && close_view_move(-1, GAME_MODEL_CARTRIDGE, &to_front));
    for (parts = 0; width > whole; parts++) {
        CHECK(parts < 100 && is_large == (width >= 944.0f * SHRINK_MIN) && close_view_covers_label());
        wait(1);
    }

    // Without the pack for labels, the memory of the look goes back at once
    close_view_leave();
    wait(100);
    CHECK(close_view_move(1, GAME_MODEL_BOX, &to_front) && open_kind == BOX_SCANS_BOX && is_looking);
    close_view_leave();
    wait(100);
    in_pack = false;
    rooms_back = 0;
    CHECK(close_view_move(1, GAME_MODEL_CARTRIDGE, &to_front) && !is_open && rooms_back == 1);
    close_view_close();
    CHECK(rooms_back == 1);
    return 0;
}
