// The console stops at 0 / 0, 1 / 0 and at a float that is too large for an int. This runs the zoom and the 3D drawing with a trap for them.
#define _GNU_SOURCE
#include <assert.h>
#include <fenv.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "surface.h"

typedef struct {
    uint8_t r, g, b, a;
} color_t;
#define RGBA32(r, g, b, a) ((color_t) { (r), (g), (b), (a) })
#define color_to_packed16(c) (uint16_t)((((c).r >> 3) << 11) | (((c).g >> 3) << 6) | (((c).b >> 3) << 1) | ((c).a >> 7))
#define color_from_packed16(c) RGBA32((c) >> 8, (c) >> 3, (c) << 2, 0xFF)

typedef struct { int pos_offset, shade_offset, tex_offset, z_offset; } rdpq_trifmt_t;
typedef struct { int s0, t0, width, height; float scale_x, scale_y; bool filtering; } rdpq_blitparms_t;
#define display_get_width() 640
#define display_get_height() 480
#define TILE0 0
#define NOTHING ((void)0)
static void ignore (int first, ...) {}
#define rdpq_set_mode_standard(...) NOTHING
#define rdpq_set_mode_fill(...) NOTHING
#define rdpq_mode_combiner(...) NOTHING
#define rdpq_mode_blender(...) NOTHING
#define rdpq_mode_dithering(...) NOTHING
#define rdpq_mode_filter(...) NOTHING
#define rdpq_mode_persp(...) NOTHING
#define rdpq_set_prim_color(color) ((void)(color))
#define rdpq_load_tile ignore
#define rdpq_tex_upload_sub ignore

static int triangles, lines, blits, bands;

// The three points in the memory of the RSP
typedef struct { uint32_t words[6]; } sent_point_t;
static sent_point_t slots[3];
static uint32_t command;
#define AUTOSYNC_PIPE 0
void __rdpq_autosync_use (uint32_t resources) {}
enum { RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE, RDPQ_CMD_TRIANGLE_DATA, RDPQ_CMD_TRI_SHADE = 0x0C, RDPQ_CMD_TRI_SHADE_TEX = 0x0E };

static void rspq_write (int overlay, int id, int offset, uint32_t position, uint32_t z, uint32_t color, uint32_t texel, uint32_t w, uint32_t inv_w) {
    assert(id == RDPQ_CMD_TRIANGLE_DATA && offset % 32 == 0 && offset / 32 < 3);
    slots[offset / 32] = (sent_point_t) { { position, z, color, texel, w, inv_w } };
}
static void rdpq_write (int size, int overlay, int id, uint32_t argument) {
    assert(id == RDPQ_CMD_TRIANGLE && size == (argument & 0x200 ? 20 : -1));
    command = argument;
    triangles++;
}

/** What libdragon calculates from it */
static void rdpq_triangle (const rdpq_trifmt_t *format, const float *a, const float *b, const float *c) {
    const float *corners[3] = { a, b, c };
    bool has_image = format->tex_offset >= 0;
    for (int i = 0; i < 3; i++) {
        const float *v = corners[i];
        const float *shade = &v[format->shade_offset];
        for (int k = 0; k < 4; k++) {
            assert(shade[k] >= 0.0f && shade[k] <= 1.0f);
        }
        int16_t x = (int32_t)floorf(v[format->pos_offset] * 4.0f), y = (int32_t)floorf(v[format->pos_offset + 1] * 4.0f), s = 0, t = 0;
        int32_t w = 0, inv_w = 0;
        #define SHADE(k) ((uint32_t)(shade[k] * 255.0f))
        if (has_image) {
            const float *texel = &v[format->tex_offset];
            s = texel[0] * 32.0f;
            t = texel[1] * 32.0f;
            w = (int32_t)floorf(65536.0f * (1.0f / texel[2]));
            inv_w = (int32_t)floorf(65536.0f * texel[2]);
        }
        rspq_write(RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE_DATA, i * 32, ((uint32_t)(uint16_t)x << 16) | (uint16_t)y, 0,
            (SHADE(0) << 24) | (SHADE(1) << 16) | (SHADE(2) << 8) | SHADE(3), ((uint32_t)(uint16_t)s << 16) | (uint16_t)t, w, inv_w);
    }
    rdpq_write(has_image ? 20 : -1, RDPQ_OVL_ID, RDPQ_CMD_TRIANGLE, 0xC000 | (has_image ? 0xE00 : 0xC00));
}

static uint16_t stripes[2], screen[480][2];
static void rdpq_set_fill_color_stripes (color_t a, color_t b) {
    stripes[0] = color_to_packed16(a);
    stripes[1] = color_to_packed16(b);
}
static void rdpq_fill_rectangle (int x0, int y0, int x1, int y1) {
    for (int y = y0; y < y1; y++) {
        memcpy(screen[y], stripes, sizeof(stripes));
    }
    lines++;
}
static void rdpq_tex_blit (const surface_t *image, float x, float y, const rdpq_blitparms_t *part) {
    assert(part->s0 >= 0 && part->t0 >= 0 && part->s0 + part->width <= image->width && part->t0 + part->height <= image->height);
    blits++;
}

// Only what the zoom takes from these headers
#define MENU_STATE_H__
#define DISK_INFO_H__
#define LOOK_H__
#define STRIPS_H__
#define ASYNC_FILE_H__
typedef struct { const char *storage_prefix; } menu_t;
typedef struct { int none; } disk_info_t;
typedef struct { int none; } async_file_t;
static bool look_has_made_room (void) { return false; }
static void look_made_room (void) {}
static bool strips_can_draw (const surface_t *image) { return false; }
static int strips_begin (const surface_t *image, int width) { return 0; }

#include "scene3d.c"
#define length_of close_length_of
#define place close_place
#include "close_view.c"
#undef length_of
#undef place
#undef FLICK
#define front cartridge_front
#define light cartridge_light
#include "cartridge_model.c"

struct game_model { bool has_scan, has_images; surface_t image; };

const char *game_model_get_scans (const game_model_t *model, bool *has_front) { *has_front = true; return model->has_scan ? "scan" : NULL; }
bool game_model_has_made_room (const game_model_t *model) { return false; }
const char *game_model_get_label (const game_model_t *model) { return model->has_scan ? "scan" : NULL; }
bool box_scans_open (const char *prefix, box_scans_kind_t kind, const char *directory) { return true; }
box_scans_state_t box_scans_poll (void) { return BOX_SCANS_OPEN; }
void box_scans_cancel (void) {}

bool game_model_get_side (game_model_t *model, game_model_kind_t kind, game_model_place_t place, game_model_side_t *found) {
    static const vec3_t rights[] = { { 1, 0, 0 }, { 0, 0, -1 }, { -1, 0, 0 }, { 0, 0, 1 }, { 1, 0, 0 } };
    static const vec3_t normals[] = { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 0, -1 }, { -1, 0, 0 }, { 0, 1, 0 } };
    if (kind != GAME_MODEL_BOX && place != GAME_MODEL_FRONT) {
        return false;
    }
    float height = place == GAME_MODEL_TOP ? 0.3f : 1.1f;
    *found = (game_model_side_t) {
        .right = rights[place], .down = place == GAME_MODEL_TOP ? (vec3_t) { 0, 0, 1 } : (vec3_t) { 0, -1, 0 }, .normal = normals[place],
        .width = 1.5f, .height = height, .whole_width = 1.5f, .whole_height = height, .distance = 0.15f,
        .image = kind == GAME_MODEL_BOX && model->has_images ? &model->image : NULL,
    };
    return true;
}

static const manual_picture_t pictures[] = { [MANUAL_SHEET] = { 592, 432 }, [MANUAL_PAGE] = { 1024, 746 } };
static bool is_loaded[2];       // The sheet and the page
int manual_file_count (void) { return 2; }
void manual_file_close (void) {}
const manual_picture_t *manual_file_get (int sheet, manual_part_t part) { return &pictures[part]; }
void manual_cache_clear (void) {}
void manual_cache_begin (void) {}
void manual_cache_draw_again (void) {}
int manual_cache_band_height (const manual_picture_t *picture) { return 64; }
bool manual_cache_want (int sheet, manual_part_t part, int first, int last, manual_want_t want) {
    assert(first >= 0 && last < pictures[part].height);
    return is_loaded[part];
}
manual_cache_state_t manual_cache_poll (void) { return MANUAL_CACHE_OK; }
void *manual_cache_get (int sheet, manual_part_t part, int band, uint32_t *serial) { return is_loaded[part] ? &triangles : NULL; }
void block_image_draw (const block_image_part_t *part) {
    assert(part->x >= 0 && part->x + part->width <= part->picture_width + 0.01f);
    bands++;
}

/** Everything the viewer may ask for in a frame */
static void draw_frame (game_model_t *it, game_model_kind_t of, const pose_t *whole) {
    pose_t pose = close_view_get_pose(whole);
    float yaw, pitch;
    close_view_get_turn(&yaw, &pitch);
    close_view_has_closer();
    close_view_can_move();
    close_view_has_sides();
    close_view_begin();
    close_view_is_same();
    close_view_covers_label();
    close_view_draw();
    close_view_draw_again();

    area_t area;
    pose_t real_size = pose;
    if (of == GAME_MODEL_CARTRIDGE) {
        real_size.scale *= 0.0128f;
        cartridge_look_t look = { .shell = RGBA32(130, 130, 140, 255), .scan = &it->image, .reading_light = close_view_get_amount() };
        scene3d_mirror_begin(-0.74f, 312, RGBA32(51, 40, 30, 255), RGBA32(8, 6, 4, 255));
        cartridge_model_draw(&real_size, &look);
        scene3d_mirror_end();
        cartridge_model_draw(&real_size, &look);
    } else {
        scene3d_set_material(&scene3d_glossy);
        scene3d_begin_images();
        scene3d_image(&pose, (vec3_t[]) { { -0.75f, 0.55f, 0.15f }, { 0.75f, 0.55f, 0.15f }, { -0.75f, -0.55f, 0.15f } }, (vec3_t) { 0, 0, 1 },
            &it->image, 0, 0, it->image.width, it->image.height);
    }
    if (scene3d_get_covered(&real_size, 0.7f, -0.5f, 0.5f, 0.15f, &area)) {
        assert(area.x0 >= 0 && area.y0 >= 0 && area.x1 <= 640 && area.y1 <= 480);
    }
}

/** The narrow image has to look like the rectangles that fill the screen. */
static void compare_gradients (void) {
    surface_t image = surface_alloc(FMT_RGBA16, 4, 480);
    for (int i = 0; i < 300; i++) {
        color_t c[4];
        for (int k = 0; k < 4; k++) {
            c[k] = RGBA32(rand() % 256, rand() % 256, rand() % 256, 255);
        }
        int middle = i ? (rand() % 241) * 2 : 312;
        scene3d_gradient(0, middle, c[0], c[1]);
        scene3d_gradient(middle, 480, c[2], c[3]);
        scene3d_gradient_to_image(&image, 0, middle, c[0], c[1]);
        scene3d_gradient_to_image(&image, middle, 480, c[2], c[3]);
        for (int y = 0; y < 480; y++) {
            const uint16_t *line = (const uint16_t *)((const uint8_t *)image.buffer + (y * image.stride));
            for (int x = 0; x < 4; x++) {
                assert(line[x] == screen[y][x & 1]);
            }
        }
    }
    surface_free(&image);
}

static float random_from (float low, float high) {
    return low + ((high - low) * (rand() % 1001) / 1000.0f);
}

static int by_words (const void *a, const void *b) {
    return memcmp(a, b, sizeof(sent_point_t));
}

/** With points that are sent once, the RSP has to have the same three points as with rdpq_triangle. */
static void compare_triangles (void) {
    vertex_t points[6];
    for (int i = 0; i < 20000; i++) {
        if (i % 50 == 0) {
            for (int k = 0; k < 6; k++) {
                points[k] = (vertex_t) {
                    random_from(-3000, 3000), random_from(-3000, 3000), { random_from(0, 1), random_from(0, 1), random_from(0, 1), 1 },
                    random_from(0, 200), random_from(0, 200), random_from(0.1f, 20), 1, 0,
                };
            }
            begin_triangles();
        }
        const rdpq_trifmt_t *format = (i / 50) % 2 ? &format_image : &format_plain;
        int a = rand() % 6, b = (a + 1 + (rand() % 5)) % 6, c = rand() % 6;
        while (c == a || c == b) {
            c = (c + 1) % 6;
        }
        draw_triangle(format, &points[a], &points[b], &points[c]);
        sent_point_t kept[3], got[3];
        uint32_t got_command = command;
        memcpy(kept, slots, sizeof(slots));
        memcpy(got, slots, sizeof(slots));
        rdpq_triangle(format, (float *)&points[a], (float *)&points[b], (float *)&points[c]);
        qsort(got, 3, sizeof(got[0]), by_words);
        qsort(slots, 3, sizeof(slots[0]), by_words);
        assert(got_command == command && memcmp(got, slots, sizeof(got)) == 0);
        memcpy(slots, kept, sizeof(slots));
    }
}

static void play (game_model_t *it, game_model_kind_t of) {
    menu_t menu = { "sd:/" };
    pose_t whole = scene3d_pose(0, 0, 0, (vec3_t) { 0, 0, 0 }, 1.0f);
    close_view_open(&menu, it);
    draw_frame(it, of, &whole);     // Before anybody was close: there was a 0 / 0
    for (int i = 0; i < 1500; i++) {
        switch (rand() % 40) {
            case 0: case 1: case 2: close_view_move(1, of, &whole); break;
            case 3: close_view_move(-1, of, &whole); break;
            case 4: close_view_leave(); break;
            case 5: close_view_turn(rand() % 2 ? 1 : -1); break;
            case 6: case 7: close_view_read_on(); break;
            case 8: is_loaded[rand() % 2] = rand() % 2; break;
            case 9: it->has_images = rand() % 2; break;
        }
        if (!close_view_is_wanted() && close_view_get_amount() == 0.0f) {
            float half = (float)M_PI / 2;
            whole = scene3d_pose(i % 3 ? random_from(-4, 4) : half * (rand() % 5), i % 3 ? random_from(-1.35f, 1.35f) : 0, 0, (vec3_t) { 0, 0, 0 }, i % 7 ? 1.0f : 0.0f);
        }
        float stick = rand() % 3 ? 0.0f : 1.0f;
        close_view_update(rand() % 5 ? 1 / 60.0f : random_from(0, 0.1f), stick * random_from(-1, 1), stick * random_from(-1, 1));
        draw_frame(it, of, &whole);
        if (rand() % 4) {
            close_view_poll();
        }
    }
    close_view_close();
}

/** The scan arrives when nothing moves any more. The drawing of the last frame doesn't have it. */
static void check_late_page (game_model_t *it, game_model_kind_t of) {
    menu_t menu = { "sd:/" };
    pose_t whole = scene3d_pose(0, 0, 0, (vec3_t) { 0, 0, 0 }, 1.0f);
    is_loaded[MANUAL_SHEET] = true;
    is_loaded[MANUAL_PAGE] = false;
    close_view_open(&menu, it);
    for (int step = 0; step < 2; step++) {
        close_view_move(1, of, &whole);
        for (int i = 0; i < 100; i++) {
            close_view_update(1 / 60.0f, 0, 0);
            close_view_begin();
            assert(!is_large || !close_view_is_same());
            close_view_poll();
        }
    }
    assert(is_large && !is_complete);
    is_loaded[MANUAL_PAGE] = true;
    for (int i = 0; i < 3; i++) {
        close_view_update(1 / 60.0f, 0, 0);
        close_view_begin();
        assert(is_complete && close_view_is_same() == (i > 0));
    }
    close_view_close();
}

int main (void) {
    feenableexcept(FE_INVALID | FE_DIVBYZERO | FE_OVERFLOW);

    // Nothing to draw
    color_t color = RGBA32(200, 100, 0, 255);
    pose_t pose = scene3d_pose(0, 0, 0, (vec3_t) { 0, 0, 0 }, 1.0f);
    scene3d_set_material(&scene3d_glossy);
    scene3d_gradient(100, 100, color, color);
    scene3d_gradient_part(100, 90, color, color, &(area_t) { 0, 0, 640, 480 });
    scene3d_line(&pose, (vec3_t) { 1, 1, 0 }, (vec3_t) { 1, 1, 0 }, 1.0f, (vec3_t) { 0, 0, 1 }, color);
    surface_t image = surface_alloc(FMT_RGBA16, 158, 112);
    memset(image.buffer, 0x55, image.height * image.stride);
    vec3_t corners[] = { { -1, 1, 0 }, { 1, 1, 0 }, { -1, -1, 0 } };
    scene3d_image(&pose, corners, (vec3_t) { 0, 0, 1 }, &image, 0, 0, 0, 10);
    scene3d_image(&pose, corners, (vec3_t) { 0, 0, 1 }, &image, 5, 10, 10, 10);
    assert(triangles == 0 && lines == 0);

    compare_triangles();
    compare_gradients();
    srand(1);

    // Up to the camera and past it
    scene3d_set_camera(0, 320, 196);
    for (int i = 0; i <= 18; i++) {
        pose = scene3d_pose(0, 0, 0, (vec3_t) { 0, 0, i * 0.5f }, 1.0f);
        scene3d_get_facing(&pose, (vec3_t) { 0, 0, 0 }, (vec3_t) { 0, 0, 1 });
        scene3d_image(&pose, corners, (vec3_t) { 0, 0, 1 }, &image, 0, 0, 158, 112);
        scene3d_polygon(&pose, corners, 3, (vec3_t) { 0, 0, 1 }, color);
    }
    scene3d_set_camera(0.13f, 320, 196);

    for (int i = 0; i < 12; i++) {
        game_model_t it = { .has_scan = i / 3 % 2, .has_images = i / 6, .image = image };
        play(&it, i % 3);
    }
    check_late_page(&(game_model_t) { .has_scan = true, .has_images = true, .image = image }, GAME_MODEL_BOX);
    check_late_page(&(game_model_t) { .has_scan = true, .has_images = true, .image = image }, GAME_MODEL_CARTRIDGE);
    assert(triangles > 10000 && lines > 10000 && blits > 100 && bands > 100);
    surface_free(&image);
    return 0;
}
