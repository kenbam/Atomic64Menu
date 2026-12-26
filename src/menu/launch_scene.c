/**
 * @file launch_scene.c
 * @brief A cartridge that goes into the slot while its game loads
 * @ingroup menu
 *
 * Loading never waits for a frame, except for the last one.
 */

#include <math.h>
#include <string.h>

#include "game_viewer.h"
#include "launch_scene.h"
#include "sound.h"
#include "utils/utils.h"

#define FRAME_MS        (30)        // Drawing slows the loading down a little
#define ARRIVE_SECONDS  (0.36f)
#define CAMERA_DOWN     (0.32f)
#define CENTER_Y        (250.0f)
#define DECK_Y          (-0.42f)
#define DECK_FRONT      (0.62f)
#define DECK_BACK       (-0.75f)
#define DECK_X          (1.18f)
#define SLOT_X          (0.80f)
#define SLOT_Z          (0.17f)
#define HOVER           (0.24f)     // Between the cartridge and the slot
#define DEPTH           (0.46f)     // Of the cartridge in the slot
#define LAMPS           (16)

static game_model_t *model = NULL;
static char *title = NULL;
static game_model_kind_t start_kind;
static pose_t start_pose;
static float start_yaw;
static uint32_t started;
static uint32_t last_frame;
static float depth;


bool launch_scene_start (menu_t *menu, component_rect_t from) {
    launch_scene_end();
    model = game_viewer_take_model(&start_kind, &start_pose);
    scene3d_set_camera(CAMERA_DOWN, CENTER_Y);
    if (!model) {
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
    }
    start_yaw = atan2f(start_pose.rotation[0][2], start_pose.rotation[0][0]);
    const char *name = menu->load.rom_info.metadata.name;
    title = strdup(name[0] ? name : path_last_get(menu->load.rom_path));
    started = TICKS_READ();
    last_frame = started - TICKS_FROM_MS(FRAME_MS);
    depth = 0.0f;
    return true;
}

void launch_scene_end (void) {
    game_model_free(model);
    model = NULL;
    free(title);
    title = NULL;
}

static const pose_t deck = { .rotation = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, .scale = 1.0f };

static void deck_top (float x0, float z0, float x1, float z1, color_t color) {
    scene3d_polygon(&deck, (vec3_t[]) { { x0, DECK_Y, z1 }, { x1, DECK_Y, z1 }, { x1, DECK_Y, z0 }, { x0, DECK_Y, z0 } },
        4, (vec3_t) { 0, 1, 0 }, color);
}

static color_t blend (color_t a, color_t b, float t) {
    return RGBA32((int)(a.r + ((b.r - a.r) * t)), (int)(a.g + ((b.g - a.g) * t)), (int)(a.b + ((b.b - a.b) * t)), 0xFF);
}

/** A part of the edge of the slot, which starts to glow. */
static void slot_edge (float x0, float z0, float x1, float z1, color_t color) {
    scene3d_polygon(&deck, (vec3_t[]) { { x0, DECK_Y, z1 }, { x1, DECK_Y, z1 }, { x1, DECK_Y, z0 }, { x0, DECK_Y, z0 } },
        4, (vec3_t) { 0, 0, 0 }, color);
}

static void draw_deck_back (color_t color, color_t edge) {
    // The top, and the slot in it with the far wall inside
    deck_top(-DECK_X, DECK_BACK, DECK_X, DECK_FRONT, color);
    slot_edge(-SLOT_X - 0.04f, -SLOT_Z - 0.04f, SLOT_X + 0.04f, SLOT_Z + 0.04f, edge);
    deck_top(-SLOT_X, -SLOT_Z, SLOT_X, SLOT_Z, RGBA32(0x04, 0x04, 0x06, 0xFF));
}

static void draw_deck_front (color_t color, color_t light, color_t glow, float progress) {
    const float bottom = DECK_Y - 1.0f, edge = DECK_FRONT + 0.07f, drop = DECK_Y - 0.07f;
    // In front of the cartridge: the rest of the top, a slanted edge and the front
    slot_edge(-SLOT_X - 0.04f, SLOT_Z, SLOT_X + 0.04f, SLOT_Z + 0.04f, glow);
    deck_top(-DECK_X, SLOT_Z + 0.04f, DECK_X, DECK_FRONT, color);
    scene3d_polygon(&deck, (vec3_t[]) { { -DECK_X, drop, edge }, { DECK_X, drop, edge }, { DECK_X, DECK_Y, DECK_FRONT }, { -DECK_X, DECK_Y, DECK_FRONT } },
        4, (vec3_t) { 0, 0.707f, 0.707f }, color);
    scene3d_polygon(&deck, (vec3_t[]) { { -DECK_X, bottom, edge }, { DECK_X, bottom, edge }, { DECK_X, drop, edge }, { -DECK_X, drop, edge } },
        4, (vec3_t) { 0, 0, 1 }, color);

    // One lamp after the other
    const float size = 0.058f, gap = 0.03f, y = drop - 0.17f;
    float x = -((LAMPS * (size + gap)) - gap) / 2;
    for (int i = 0; i < LAMPS; i++, x += size + gap) {
        color_t lamp = (progress * LAMPS) > i ? light : RGBA32(0x10, 0x10, 0x14, 0xFF);
        scene3d_polygon(&deck, (vec3_t[]) { { x, y, edge }, { x + size, y, edge }, { x + size, y + size, edge }, { x, y + size, edge } },
            4, (vec3_t) { 0, 0, 0 }, lamp);
    }
}

static void draw (surface_t *display, float progress, const char *message, bool last) {
    float arrived = last ? 1.0f : fminf(1.0f, TICKS_TO_MS(TICKS_SINCE(started)) / (ARRIVE_SECONDS * 1000.0f));
    float t = arrived * arrived * (3.0f - (2.0f * arrived));
    float scale = start_pose.scale + ((1.0f - start_pose.scale) * t);
    vec3_t slot = { 0, DECK_Y + (CARTRIDGE_HEIGHT / 2) + HOVER - (depth * (HOVER + DEPTH)), 0 };
    vec3_t from = start_pose.position;
    vec3_t position = {
        from.x + ((slot.x - from.x) * t),
        from.y + ((slot.y - from.y) * t) + (0.30f * sinf(arrived * (float)M_PI)),
        from.z + ((slot.z - from.z) * t),
    };
    // The box turns once on the way and is a cartridge when its front comes back.
    bool changing = start_kind == GAME_MODEL_BOX;
    float yaw = (start_yaw * (1.0f - t)) + (changing ? 2.0f * (float)M_PI * t : 0.0f);
    pose_t pose = scene3d_pose(yaw, 0, 0, position, scale);

    game_model_prepare(model);
    rdpq_attach(display, NULL);
    color_t c = game_model_get_color(model);
    #define SHADE(amount) RGBA32((int)(c.r * (amount)), (int)(c.g * (amount)), (int)(c.b * (amount)), 0xFF)
    scene3d_set_camera(CAMERA_DOWN, CENTER_Y);
    scene3d_gradient(0, display_get_height(), SHADE(0.04f), SHADE(0.40f));
    #undef SHADE
    float bright = 255.0f / MAX(c.r, MAX(c.g, c.b));
    color_t light = RGBA32((int)(c.r * bright), (int)(c.g * bright), (int)(c.b * bright), 0xFF);
    color_t glow = blend(RGBA32(0x20, 0x20, 0x26, 0xFF), light, progress);
    color_t plastic = RGBA32(0x48, 0x4A, 0x54, 0xFF);

    scene3d_begin_plain();
    draw_deck_back(plastic, glow);
    if (t >= 1.0f) {
        game_model_draw(model, GAME_MODEL_CARTRIDGE, &pose);
    }
    scene3d_begin_plain();
    draw_deck_front(plastic, light, glow, progress);
    if (t < 1.0f) {
        game_model_draw(model, changing && t < 0.5f ? GAME_MODEL_BOX : GAME_MODEL_CARTRIDGE, &pose);
    }
    ui_components_main_text_draw(STL_DEFAULT, ALIGN_CENTER, VALIGN_TOP, "%s\n%s", title ? title : "", message ? message : "");
    rdpq_detach_show();
}

static void draw_when_due (float progress, float target, const char *message, bool last) {
    float ms = TICKS_TO_MS(TICKS_SINCE(last_frame));
    if (!model || (!last && ms < FRAME_MS)) {
        return;
    }
    surface_t *display = last ? display_get() : display_try_get();
    if (!display) {
        return;
    }
    last_frame = TICKS_READ();
    depth = last ? target : depth + ((target - depth) * (1.0f - expf(-ms / 60.0f)));
    draw(display, progress, message, last);
}

void launch_scene_draw_waiting (const char *message) {
    draw_when_due(0.0f, 0.0f, message, false);
}

void launch_scene_draw_progress (float progress) {
    bool last = progress >= 1.0f;
    if (last) {
        sound_play_effect(SFX_INSERT);
    }
    draw_when_due(progress, progress, NULL, last);
}
