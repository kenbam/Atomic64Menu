/**
 * @file game_viewer.c
 * @brief Shows the box and the cartridge or disk of the open game on the whole screen, to turn it with the stick
 * @ingroup menu
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "canvas.h"
#include "facts.h"
#include "game_viewer.h"
#include "look.h"
#include "remote.h"
#include "sound.h"
#include "ui_components/constants.h"

#define OPEN_SECONDS    (0.28f)
#define SWAP_SECONDS    (0.40f)
#define TURN_SPEED      (3.6f)      // Radians per second with the stick at its end
#define STICK_MAX       (75.0f)
#define STICK_DEAD      (8)
#define PITCH_MAX       (1.35f)
#define CENTER_Y        (196.0f)
#define FLOOR_Y         (-0.74f)
#define HORIZON         (312)
#define TEXT_X          (VISIBLE_AREA_X0 + TEXT_MARGIN_HORIZONTAL)
#define TEXT_Y          (LAYOUT_ACTIONS_SEPARATOR_Y + BORDER_THICKNESS + TEXT_MARGIN_VERTICAL)
#define FACT_Y          (394)       // The last line
#define FACT_CHARS      (108)       // Two lines
#define FACT_LINE       (60)
#define LINE_HEIGHT     (19)
#define TEXT_WIDTH      (VISIBLE_AREA_WIDTH - (TEXT_MARGIN_HORIZONTAL * 2))

static game_model_t *model = NULL;
static game_model_kind_t kind;
static pose_t pose;
static component_rect_t start;
static float opened;                // From 0 to 1
static float swapping;              // From 0 to 1 while the box becomes the cartridge or back
static float yaw, pitch, yaw_speed, pitch_speed;
static float idle_time;             // For a slow sway, so that the light moves over it
static uint32_t last_frame;
static const char *facts = NULL;
static unsigned int facts_turn;
static rdpq_paragraph_t *fact = NULL;
static bool shows_back;

static void free_fact (void *paragraph) {
    rdpq_paragraph_free(paragraph);
}

static void forget_fact (void) {
    if (fact) {
        rdpq_call_deferred(free_fact, fact);    // The last frame may still draw it
        fact = NULL;
    }
}


void game_viewer_open (game_model_t *new_model, component_rect_t from) {
    game_viewer_close();
    model = new_model;
    kind = GAME_MODEL_BOX;
    start = from;
    opened = 0.0f;
    swapping = 1.0f;
    yaw = pitch = yaw_speed = pitch_speed = 0.0f;
    idle_time = 0.0f;
    last_frame = TICKS_READ();
    shows_back = false;
}

void game_viewer_close (void) {
    game_model_free(model);
    model = NULL;
    facts = NULL;
    forget_fact();
}

void game_viewer_set_facts (const char *text, unsigned int turn) {
    facts = text;
    facts_turn = turn;
}

/** Another one each time the box is turned around. */
static void update_fact (void) {
    float facing = pose.rotation[2][2];
    bool back = kind == GAME_MODEL_BOX && facing < (shows_back ? 0.0f : -0.35f);
    if (!facts || back == shows_back) {
        return;
    }
    shows_back = back;
    char text[FACT_LENGTH];
    forget_fact();
    if (back && facts_pick(facts, facts_turn++, 60.0f, FACT_CHARS, NULL, text)) {
        facts_break_lines(text, FACT_LINE);
        char *escaped = ui_components_text_escape(text);
        const char *shown = escaped ? escaped : text;
        fact = fonts_build(&(rdpq_textparms_t) {
            .style_id = STL_DEFAULT, .width = TEXT_WIDTH, .height = 80, .align = ALIGN_CENTER, .wrap = WRAP_WORD,
        }, shown, strlen(shown));
        free(escaped);
    }
}

bool game_viewer_is_open (void) {
    return model != NULL;
}

game_model_t *game_viewer_take_model (game_model_kind_t *model_kind, pose_t *model_pose) {
    game_model_t *taken = model;
    *model_kind = kind;
    *model_pose = pose;
    model = NULL;
    return taken;
}

static float clamp (float value, float low, float high) {
    return fminf(high, fmaxf(low, value));
}

/** The stick, or the d-pad and the C buttons, from -1 to 1. */
static void read_direction (float *x, float *y) {
    *x = *y = 0.0f;
    JOYPAD_PORT_FOREACH (port) {
        joypad_inputs_t inputs = joypad_get_inputs(port);
        joypad_buttons_t buttons = remote_get_buttons(port);
        if (abs(inputs.stick_x) > STICK_DEAD || abs(inputs.stick_y) > STICK_DEAD) {
            *x += inputs.stick_x / STICK_MAX;
            *y += inputs.stick_y / STICK_MAX;
        }
        *x += (buttons.d_right || buttons.c_right) - (buttons.d_left || buttons.c_left);
        *y += (buttons.d_up || buttons.c_up) - (buttons.d_down || buttons.c_down);
    }
    *x = clamp(*x, -1.0f, 1.0f);
    *y = clamp(*y, -1.0f, 1.0f);
}

static void update (float seconds) {
    float x, y;
    read_direction(&x, &y);
    // It follows the stick at once, and rolls on for a moment when it is released.
    float grip = 1.0f - expf(-seconds * (x != 0.0f || y != 0.0f ? 14.0f : 3.0f));
    yaw_speed += ((x * TURN_SPEED) - yaw_speed) * grip;
    pitch_speed += ((-y * TURN_SPEED * 0.8f) - pitch_speed) * grip;
    yaw += yaw_speed * seconds;
    pitch = clamp(pitch + (pitch_speed * seconds), -PITCH_MAX, PITCH_MAX);

    idle_time += seconds;
    opened = fminf(1.0f, opened + (seconds / OPEN_SECONDS));
    float before = swapping;
    swapping = fminf(1.0f, swapping + (seconds / SWAP_SECONDS));
    if (before < 0.5f && swapping >= 0.5f) {
        kind = kind == GAME_MODEL_BOX ? game_model_get_content(model) : GAME_MODEL_BOX;
    }
}

static pose_t get_pose (void) {
    float left = 1.0f - opened;
    left = left * left * left;
    float width, height;
    game_model_get_box_size(model, &width, &height);
    vec3_t from = scene3d_from_screen(start.x + (start.width / 2), start.y + (start.height / 2));
    float from_scale = start.width > 0 ? start.width / (width * 240.0f) : 0.1f;
    float bump = sinf(swapping * (float)M_PI);
    // Edge on in the middle of the turn, where the change is not visible
    float turn = swapping < 0.5f ? swapping * (float)M_PI : (swapping - 1.0f) * (float)M_PI;
    // Turned a little, so that it looks solid right away
    float sway = 0.09f * sinf(idle_time * 0.9f);
    return scene3d_pose(yaw + turn - ((0.42f + sway) * (1.0f - left)), pitch + (0.10f * (1.0f - left)), 0.0f,
        (vec3_t) { from.x * left, (from.y * left) + (0.06f * bump), from.z * left }, from_scale + ((1.0f - from_scale) * (1.0f - left)));
}

/** On a dark band, because the box can come close and be bright. */
static void draw_fact (void) {
    int y = FACT_Y - ((fact->nlines - 1) * LINE_HEIGHT);
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_FLAT);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
    rdpq_set_prim_color(RGBA32(0, 0, 0, 0xA0));
    rdpq_fill_rectangle(0, y - 8, display_get_width(), FACT_Y + LINE_HEIGHT + 7);
    canvas_paragraph(fact, TEXT_X, y, false);
}

static void draw (surface_t *display, const char *message) {
    game_model_prepare(model);
    color_t c = game_model_get_color(model);
    #define SHADE(amount) RGBA32((int)(c.r * (amount)), (int)(c.g * (amount)), (int)(c.b * (amount)), 0xFF)
    rdpq_attach(display, NULL);
    scene3d_gradient(0, HORIZON, SHADE(0.04f), SHADE(0.42f));
    scene3d_gradient(HORIZON, display_get_height(), SHADE(0.20f), SHADE(0.03f));
    #undef SHADE

    if (opened > 0.6f) {
        scene3d_mirror(true, FLOOR_Y);
        game_model_draw(model, kind, &pose);
        scene3d_mirror(false, 0);
    }
    game_model_draw(model, kind, &pose);

    if (fact && !message) {
        draw_fact();
    }
    char actions[40];
    snprintf(actions, sizeof(actions), "Stick: Turn | R: %s",
        kind != GAME_MODEL_BOX ? "Box" : game_model_get_content(model) == GAME_MODEL_DISK ? "Disk" : "Cartridge");
    if (look_is_active()) {
        // The controls of a look need canvas_show()
        canvas_line(STL_YELLOW, ALIGN_CENTER, TEXT_X, TEXT_Y, TEXT_WIDTH, message ? message : "", NULL);
        char keys[64];
        snprintf(keys, sizeof(keys), "A: Play | B: Back | %s", actions);
        look_draw_keys(keys, TEXT_X, TEXT_Y + 20, TEXT_WIDTH, false);
    } else {
        if (message) {
            ui_components_actions_bar_text_draw(STL_YELLOW, ALIGN_CENTER, VALIGN_TOP, "%s", message);
        }
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_LEFT, VALIGN_TOP, "\nA: Play | B: Back");
        ui_components_actions_bar_text_draw(STL_DEFAULT, ALIGN_RIGHT, VALIGN_TOP, "\n%s", actions);
    }
    rdpq_detach_show();
}

bool game_viewer_display (menu_t *menu, surface_t *display, const char *message) {
    uint32_t now = TICKS_READ();
    float seconds = fminf(0.1f, TICKS_TO_US(now - last_frame) / 1000000.0f);
    last_frame = now;

    if (menu->actions.back || menu->actions.look) {
        sound_play_effect(SFX_EXIT);
        game_viewer_close();
    } else if (menu->actions.options && swapping >= 1.0f) {
        swapping = 0.0f;
        sound_play_effect(SFX_SETTING);
    }
    if (!model) {
        return false;
    }
    update(seconds);
    scene3d_set_camera(GAME_VIEWER_CAMERA_DOWN, display_get_width() / 2, CENTER_Y);
    pose = get_pose();
    update_fact();
    draw(display, message);
    return menu->actions.enter;
}
