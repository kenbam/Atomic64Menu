/**
 * @file launch_scene.c
 * @brief A cartridge that goes into the slot while its game loads
 * @ingroup menu
 *
 * Loading never waits for a frame, except for the last one.
 */

#include <math.h>
#include <string.h>

#include "canvas.h"
#include "cartridge_model.h"
#include "console_model.h"
#include "fonts.h"
#include "game_name.h"
#include "game_viewer.h"
#include "launch_scene.h"
#include "sound.h"
#include "ui_components/constants.h"
#include "utils/utils.h"

#define FRAME_MS        (24)        // Between two frames, for loading
#define ARRIVE_SECONDS  (0.36f)
#define CAMERA_DOWN     (0.60f)
#define CENTER_Y        (268.0f)
#define CONSOLE_SCALE   (0.0073f)
#define HOVER           (12.0f)     // Between the cartridge and the slot, in millimeters
#define TITLE_Y         (380)       // Below the console
#define TEXT_X          (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL)
#define TEXT_WIDTH      (VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2))
#define PICTURE_WIDTH   (256)
#define PICTURE_HEIGHT  (184)

static game_model_t *model = NULL;
static char *title = NULL;
static char *mod = NULL;            // Below the title
static game_model_kind_t start_kind;
static pose_t start_pose;
static float start_yaw;
static float start_pitch;
static uint64_t started;            // In milliseconds. Copying a large pak takes longer than a tick counter lasts.
static uint64_t last_frame;
static bool loading;
static float depth;
static bool clicked;
static surface_t picture;           // The cartridge over the slot. From there on it only slides.


bool launch_scene_start (menu_t *menu, component_rect_t from) {
    launch_scene_end();
    if (!game_model_is_enabled(menu) || !console_model_init()) {
        return false;
    }
    model = game_viewer_take_model(&start_kind, &start_pose);
    float x, y;
    if (model) {
        // The camera of the viewer looks another way. Start at the same place on the screen.
        scene3d_project(&start_pose, (vec3_t) { 0, 0, 0 }, &x, &y);
        start_pitch = atan2f(start_pose.rotation[2][1], start_pose.rotation[1][1]) + GAME_VIEWER_CAMERA_DOWN - CAMERA_DOWN;
    }
    scene3d_set_camera(CAMERA_DOWN, display_get_width() / 2, CENTER_Y);
    if (model) {
        start_pose.position = scene3d_from_screen(x, y);
    } else {
        model = game_model_create(menu);
        if (!model) {
            return false;
        }
        float width, height;
        game_model_get_box_size(model, &width, &height);
        start_kind = GAME_MODEL_BOX;
        start_pose = from.width > 0 ?
            scene3d_pose(0, 0, 0, scene3d_from_screen(from.x + (from.width / 2), from.y + (from.height / 2)), from.width / (width * 240.0f)) :
            scene3d_pose(0, 0, 0, (vec3_t) { 0, 1.6f, 0 }, 1.0f);
        start_pitch = -CAMERA_DOWN;     // Flat on the screen, as on the page
    }
    game_model_load_images(model);
    start_yaw = atan2f(start_pose.rotation[0][2], start_pose.rotation[0][0]);
    const char *name = menu->load.rom_info.metadata.name;
    char file_name[GAME_NAME_LENGTH];
    game_name_from_file(path_last_get(menu->load.rom_path), file_name, sizeof(file_name));
    title = strdup(name[0] ? name : file_name);
    mod = strdup(menu->load.rom_info.settings.mod);
    started = get_ticks_ms();
    last_frame = started - FRAME_MS;
    loading = false;
    depth = 0.0f;
    clicked = false;
    return true;
}

void launch_scene_end (void) {
    if (model) {
        canvas_forget();    // It drew several frames without the canvas
    }
    game_model_free(model);
    model = NULL;
    free(title);
    title = NULL;
    free(mod);
    mod = NULL;
    console_model_free();
    if (picture.buffer) {
        rspq_wait();
        surface_free(&picture);
    }
}

/** On the black panel of the console. */
static void draw_percent (const pose_t *console, float progress) {
    float x, y;
    scene3d_project(console, (vec3_t) { 0, 40.0f, 86.0f }, &x, &y);
    rdpq_text_printf(&(rdpq_textparms_t) { .style_id = STL_DEFAULT, .width = 80, .height = 24, .align = ALIGN_CENTER, .valign = VALIGN_CENTER },
        FNT_DEFAULT, x - 40, y - 12, "%d%%", (int)(progress * 100.0f));
}

static vec3_t get_place (float in) {
    float height = CONSOLE_SLOT_Y + HOVER - (in * (HOVER + CONSOLE_SLOT_DEPTH));
    return (vec3_t) { 0, (height + (CARTRIDGE_HEIGHT / 2)) * CONSOLE_SCALE, CONSOLE_SLOT_Z * CONSOLE_SCALE };
}

static void make_picture (void) {
    picture = surface_alloc(FMT_RGBA16, PICTURE_WIDTH, PICTURE_HEIGHT);
    if (!picture.buffer) {
        return;
    }
    pose_t pose = scene3d_pose(0, 0, 0, get_place(0.5f), CONSOLE_SCALE / CARTRIDGE_SCALE);
    float x, y;
    scene3d_set_camera(CAMERA_DOWN, 0, 0);
    scene3d_project(&pose, (vec3_t) { 0, 0, 0 }, &x, &y);
    scene3d_set_camera(CAMERA_DOWN, PICTURE_WIDTH / 2, (PICTURE_HEIGHT / 2) - y);
    rdpq_attach(&picture, NULL);
    // Without alpha, so that only the cartridge is copied
    rdpq_clear(RGBA32(0, 0, 0, 0));
    game_model_draw(model, GAME_MODEL_CARTRIDGE, &pose);
    rdpq_detach();
}

static void draw (surface_t *display, float progress, const char *message, bool last) {
    float arrived = last ? 1.0f : fminf(1.0f, (get_ticks_ms() - started) / (ARRIVE_SECONDS * 1000.0f));
    float t = arrived * arrived * (3.0f - (2.0f * arrived));
    const float cartridge_scale = CONSOLE_SCALE / CARTRIDGE_SCALE;
    float scale = start_pose.scale + ((cartridge_scale - start_pose.scale) * t);
    vec3_t slot = get_place(depth);
    vec3_t from = start_pose.position;
    vec3_t position = {
        from.x + ((slot.x - from.x) * t),
        from.y + ((slot.y - from.y) * t) + (0.25f * sinf(arrived * (float)M_PI)),
        from.z + ((slot.z - from.z) * t),
    };
    // The box turns once on the way and is a cartridge when its front comes back.
    bool changing = start_kind == GAME_MODEL_BOX;
    float yaw = (start_yaw * (1.0f - t)) + (changing ? 2.0f * (float)M_PI * t : 0.0f);
    pose_t pose = scene3d_pose(yaw, start_pitch * (1.0f - t), 0, position, scale);
    pose_t console = scene3d_pose(0, 0, 0, (vec3_t) { 0, 0, 0 }, CONSOLE_SCALE);
    float in = fmaxf(0.0f, ((depth * (HOVER + CONSOLE_SLOT_DEPTH)) - HOVER) / CONSOLE_SLOT_DEPTH);

    game_model_prepare(model);
    if (t >= 1.0f && !picture.buffer) {
        make_picture();
    }
    rdpq_attach(display, NULL);
    color_t c = game_model_get_color(model);
    #define SHADE(amount) RGBA32((int)(c.r * (amount)), (int)(c.g * (amount)), (int)(c.b * (amount)), 0xFF)
    scene3d_set_camera(CAMERA_DOWN, display_get_width() / 2, CENTER_Y);
    scene3d_gradient(0, display_get_height(), SHADE(0.10f), SHADE(0.85f));
    #undef SHADE

    console_model_draw_behind(&console, fminf(1.0f, in * 3.0f));
    if (t >= 1.0f && picture.buffer) {
        float x, y;
        scene3d_project(&pose, (vec3_t) { 0, 0, 0 }, &x, &y);
        rdpq_set_mode_copy(true);
        rdpq_tex_blit(&picture, (int)x - (PICTURE_WIDTH / 2), (int)(y + 0.5f) - (PICTURE_HEIGHT / 2), NULL);
    } else if (t >= 1.0f) {
        game_model_draw(model, GAME_MODEL_CARTRIDGE, &pose);
    }
    // Once the cartridge is in, the power goes on
    console_model_draw_front(&console, last);
    if (t < 1.0f) {
        game_model_draw(model, changing && t < 0.5f ? GAME_MODEL_BOX : GAME_MODEL_CARTRIDGE, &pose);
    }
    canvas_line(STL_DEFAULT, ALIGN_CENTER, TEXT_X, TITLE_Y, TEXT_WIDTH, title ? title : "", NULL);
    canvas_line(message ? STL_DEFAULT : STL_YELLOW, ALIGN_CENTER, TEXT_X, TITLE_Y + 20, TEXT_WIDTH, message ? message : mod ? mod : "", NULL);
    draw_percent(&console, progress);
    rdpq_detach_show();
}

static void draw_when_due (float progress, float target, const char *message, bool last) {
    float ms = get_ticks_ms() - last_frame;
    if (!model || (!last && ms < FRAME_MS)) {
        return;
    }
    surface_t *display = last ? display_get() : display_try_get();
    if (!display) {
        return;
    }
    depth = last ? target : depth + ((target - depth) * (1.0f - expf(-ms / 60.0f)));
    draw(display, progress, message, last);
    // Counted from the end, so that most of the time is left for loading
    last_frame = get_ticks_ms();
}

void launch_scene_draw_waiting (const char *message) {
    draw_when_due(0.0f, 0.0f, message, false);
}

void launch_scene_draw_progress (float progress) {
    bool last = progress >= 1.0f;
    if (model && !loading) {
        // Nothing mixes the music while the game loads.
        loading = true;
        sound_music_fade_out();
    }
    // The game starts right after the end, so the click has to come a little earlier.
    if (progress >= 0.85f && !clicked) {
        clicked = true;
        sound_play_effect(SFX_INSERT);
    }
    draw_when_due(progress, progress, NULL, last);
}
