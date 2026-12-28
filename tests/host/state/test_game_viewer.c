/* The large picture of a side replaces the small one while the side is close. Nothing of that frame may still use the small one. */

#include <math.h>

#include "host.h"
#include "libdragon.h"
#include "menu/manual_file.h"
#include "menu/box_scans.h"
#include "surface.h"

// Only what the two views need. Nothing is drawn, but the pictures are read.
#define MENU_STATE_H__
#define DISK_INFO_H__
#define CANVAS_H__
#define LOOK_H__
#define REMOTE_H__
#define SOUND_H__
#define UI_COMPONENTS_H__
#define COMPONENTS_CONSTANTS_H__
#define DISPLAY_WIDTH                   (640)
#define DISPLAY_HEIGHT                  (480)
#define VISIBLE_AREA_X0                 (32)
#define VISIBLE_AREA_WIDTH              (576)
#define VISIBLE_AREA_HEIGHT             (432)
#define TEXT_MARGIN_HORIZONTAL          (10)
#define TEXT_MARGIN_VERTICAL            (7)
#define LAYOUT_ACTIONS_SEPARATOR_Y      (400)
#define BORDER_THICKNESS                (4)
typedef struct { uint8_t r, g, b, a; } color_t;
#define RGBA32(r, g, b, a) ((color_t) { (r), (g), (b), (a) })
typedef struct { float x, y, width, height; } component_rect_t;
typedef struct {
    const char *storage_prefix;
    struct { bool look, back, settings, enter; int options, lz_context; } actions;
} menu_t;
typedef struct { int none; } disk_info_t;
typedef struct { int nlines; } rdpq_paragraph_t;
typedef struct { int style_id, width, height, align, wrap; } rdpq_textparms_t;
typedef struct { int s0, t0, width, height; float scale_x, scale_y; bool filtering; } rdpq_blitparms_t;
typedef struct { struct { int repeats; } s; } rdpq_texparms_t;
typedef struct { int palette; } rdpq_tileparms_t;
typedef struct { int stick_x, stick_y; } joypad_inputs_t;
typedef struct { bool d_left, d_right, d_up, d_down, c_left, c_right, c_up, c_down; } joypad_buttons_t;
typedef struct { const surface_t *image; } rspq_block_t;
enum { TILE0, TILE4 = 4, ALIGN_LEFT = 0, ALIGN_CENTER, ALIGN_RIGHT, VALIGN_TOP, WRAP_WORD, STL_DEFAULT = 0, STL_YELLOW, SFX_CURSOR, SFX_SETTING, SFX_EXIT };
#define REPEAT_INFINITE                 (2048)
#define JOYPAD_PORT_COUNT               (4)
#define JOYPAD_PORT_FOREACH(port)       for (int port = 0; port < JOYPAD_PORT_COUNT; port++)
#define joypad_get_inputs(port)         ((joypad_inputs_t) { 0 })
#define remote_get_buttons(port)        ((joypad_buttons_t) { 0 })
#define remote_get_buttons_pressed(port) ((joypad_buttons_t) { 0 })
#define remote_in_view(name)            ((void)(name))
#define remote_end_step(name)           ((void)(name))
#define sound_play_effect(effect)       ((void)(effect))
#define display_get_width()             DISPLAY_WIDTH
#define display_get_height()            DISPLAY_HEIGHT
#define PhysicalAddr(pixels)            (pixels)
#define data_cache_hit_writeback(...)   ((void)0)
#define surface_make(pixels, format, w, h, s) ((surface_t) { .width = (w), .height = (h), .stride = (s), .buffer = (pixels) })
#define rdpq_attach(...)                ((void)0)
#define rdpq_detach_show()              ((void)0)
#define rdpq_mode_tlut(...)             ((void)0)
#define rdpq_mode_filter(...)           ((void)0)
#define rdpq_mode_combiner(...)         ((void)0)
#define rdpq_mode_blender(...)          ((void)0)
#define rdpq_set_mode_standard()        ((void)0)
#define rdpq_set_mode_copy(...)         ((void)0)
#define rdpq_set_mode_fill(...)         ((void)0)
#define rdpq_set_prim_color(...)        ((void)0)
#define rdpq_fill_rectangle(...)        ((void)0)
#define rdpq_set_tile(tile, format, address, pitch, ...) ((void)(address))
#define rdpq_set_tile_size(...)         ((void)0)
#define rdpq_load_tile(...)             ((void)0)
#define rdpq_tex_upload(...)            ((void)0)
#define rdpq_tex_upload_tlut(colors, ...) ((void)(colors))
#define rdpq_set_texture_image_raw(...) ((void)0)
#define rdpq_texture_rectangle(...)     ((void)0)
#define rdpq_texture_rectangle_scaled(...) ((void)0)
#define rdpq_sync_pipe()                ((void)0)
#define rdpq_call_deferred(call, arg)   call(arg)
#define rdpq_paragraph_free(text)       ((void)(text))
#define rspq_wait()                     ((void)0)
#define fonts_build(...)                ((rdpq_paragraph_t *)NULL)
#define ui_components_text_escape(text) ((char *)NULL)
#define ui_components_actions_bar_text_draw(...) ((void)0)
#define canvas_leave_block()            ((void)0)
#define canvas_paragraph(...)           ((void)0)
#define canvas_line(...)                ((void)0)
#define look_draw_keys(...)             ((void)0)
#define look_is_active()                false
#define look_get_images_freed()         0
#define look_has_made_room()            false
#define look_made_room()                ((void)0)

static rspq_block_t *block;
static const surface_t *shown;          // By the last block with a picture that was run
static int blits, runs;

static void rspq_block_begin (void) { block = calloc(1, sizeof(*block)); }
static rspq_block_t *rspq_block_end (void) {
    rspq_block_t *done = block;
    block = NULL;
    return done;
}
static void rspq_block_free (rspq_block_t *it) { free(it); }
static void rspq_block_run (const rspq_block_t *it) {
    if (it->image) {
        shown = it->image;
        CHECK(shown->height > 0);       // Stops here if it was freed
        runs++;
    }
}
static void rdpq_tex_blit (const surface_t *image, float x, float y, const rdpq_blitparms_t *part) {
    CHECK(part->s0 + part->width <= image->width && part->t0 + part->height <= image->height);
    block->image = image;
    blits++;
}

#include "menu/scene3d.h"
#include "menu/game_model.h"
void scene3d_face (pose_t *pose, vec3_t right, vec3_t down, vec3_t normal) {}
float scene3d_get_scale (float pixels) { return pixels / 240.0f; }
vec3_t scene3d_from_screen (float x, float y) { return (vec3_t) { 0 }; }
void scene3d_gradient_to_image (surface_t *image, int y0, int y1, color_t top, color_t bottom) {}
void scene3d_mirror_begin (float floor_y, int horizon, color_t far, color_t near) {}
void scene3d_mirror_end (void) {}
pose_t scene3d_pose (float yaw, float pitch, float roll, vec3_t position, float scale) {
    return (pose_t) { .rotation = { { 1 }, { 0, 1 }, { 0, 0, 1 } }, .scale = 1.0f };
}
void scene3d_set_camera (float down, float screen_x, float screen_y) {}

/** With a front only */
struct game_model { surface_t *image; bool has_large; };

static surface_t *new_picture (int width, int height) {
    surface_t *image = malloc(sizeof(*image));
    *image = (surface_t) { .width = width, .height = height };
    return image;
}
void game_model_prepare (game_model_t *model) {
    if (model->has_large && model->image->width < 320) {
        surface_t *small = model->image;
        model->image = new_picture(320, 220);
        free(small);
    }
}
bool game_model_get_side (game_model_t *model, game_model_kind_t kind, game_model_place_t place, game_model_side_t *side) {
    if (place != GAME_MODEL_FRONT) {
        return false;
    }
    *side = (game_model_side_t) { .normal = { 0, 0, 1 }, .width = 1.5f, .height = 1.1f, .whole_width = 1.5f, .whole_height = 1.1f, .image = model->image };
    return true;
}
const char *game_model_get_scans (const game_model_t *model, bool *has_front) { return NULL; }
const char *game_model_get_label (const game_model_t *model) { return NULL; }
bool game_model_has_made_room (const game_model_t *model) { return false; }
bool game_model_take_made_room (game_model_t *model) { return false; }
bool game_model_has_box_art (const game_model_t *model) { return true; }
game_model_kind_t game_model_get_content (const game_model_t *model) { return GAME_MODEL_CARTRIDGE; }
void game_model_get_box_size (game_model_t *model, float *width, float *height) { *width = 1.5f; *height = 1.1f; }
color_t game_model_get_color (const game_model_t *model) { return RGBA32(80, 80, 80, 255); }
const surface_t *game_model_get_label_image (const game_model_t *model) { return NULL; }
bool game_model_get_covered (game_model_t *model, game_model_kind_t kind, const pose_t *pose, area_t *covered) { return false; }
void game_model_set_reading_light (float amount) {}
void game_model_set_label_covered (bool covered) {}
void game_model_draw (game_model_t *model, game_model_kind_t kind, const pose_t *pose) {}
void game_model_free (game_model_t *model) { free(model ? model->image : NULL); }

int manual_file_count (void) { return 0; }
void manual_file_close (void) {}
const manual_picture_t *manual_file_get (int sheet, manual_part_t part) { return NULL; }
bool box_scans_open (const char *prefix, box_scans_kind_t kind, const char *directory) { return false; }
box_scans_state_t box_scans_poll (void) { return BOX_SCANS_FAILED; }
void box_scans_cancel (void) {}
bool memory_is_free_in_pieces (size_t bytes, size_t piece_bytes) { return true; }
bool facts_pick (const char *facts, unsigned int turn, float seconds, size_t max, const char *skip, char *text) { return false; }
void facts_break_lines (char *text, int length) {}

#include "menu/manual_cache.h"
void manual_cache_clear (void) {}
void manual_cache_begin (void) {}
void manual_cache_draw_again (void) {}
int manual_cache_band_height (const manual_picture_t *picture) { return 64; }
bool manual_cache_want (int sheet, manual_part_t part, int first, int last, manual_want_t want) { return false; }
manual_cache_state_t manual_cache_poll (void) { return MANUAL_CACHE_OK; }
void *manual_cache_get (int sheet, manual_part_t part, int band, uint32_t *serial) { return NULL; }
void block_image_draw (const block_image_part_t *part) {}

#define model   close_model
#define kind    close_kind
#include "menu/close_view.c"
#undef model
#undef kind
static uint32_t now_ms;
#undef TICKS_READ
#define TICKS_READ()                    now_ms
#undef TICKS_TO_US
#define TICKS_TO_US(ms)                 ((ms) * 1000)
#include "menu/game_viewer.c"

static void show_frame (menu_t *menu) {
    now_ms += 17;
    game_viewer_display(menu, NULL, NULL);
}

int main (void) {
    menu_t menu = { .storage_prefix = "sd:/" };
    game_model_t box = { .image = new_picture(158, 112) };
    game_viewer_open(&menu, &box, (component_rect_t) { 0, 0, 100, 100 });
    menu.actions.options = 1;
    show_frame(&menu);
    menu.actions.options = 0;
    for (int i = 0; i < 400; i++) {
        show_frame(&menu);
    }
    // Nothing moves, so the last drawing is used again.
    CHECK(shown == box.image && runs > 100 && blits > 0);
    int before = blits;
    show_frame(&menu);
    CHECK(blits == before);

    // In the very frame in which the large one comes
    box.has_large = true;
    show_frame(&menu);
    CHECK(box.image->width == 320 && shown == box.image && blits == before + 1);
    show_frame(&menu);
    CHECK(shown == box.image && blits <= before + 2);
    game_viewer_close();
    CHECK(!game_viewer_is_open());
    return 0;
}
